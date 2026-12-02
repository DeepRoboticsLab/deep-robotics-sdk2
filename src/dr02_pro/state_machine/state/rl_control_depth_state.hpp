/**
 * @file rl_control_depth_state.hpp
 * @brief RL control state using proprioceptive and depth-image observations.
 * @author DEEPRobotics
 * @date 2026-10-19
 *
 * @copyright Copyright (c) 2026 DEEPRobotics
 *
 * The state subscribes to the filtered RealSense Image topic, reuses the wyw
 * crop/clip/resize normalization, and builds the latest 8-frame depth history.
 * The runner still receives only the final normalized [8,16,32] float tensor.
 */
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include "depth_policy_runner.hpp"
#include "sensor_msgs/image_encodings.hpp"
#include "sensor_msgs/msg/image.hpp"
#include "state_base.h"

namespace deep_robotics::dr02_pro {

class RLControlDepthState : public StateBase {
private:
    RobotBasicState rbs_;
    std::mutex rbs_mutex_;
    std::atomic<int> state_run_cnt_{0};

    static constexpr int kSourceWidth = 128;
    static constexpr int kSourceHeight = 96;
    // Match Isaac's 64x48 crop (top=32, bottom=0, left=16, right=16),
    // scaled by two for the 128x96 RealSense/MuJoCo input.
    static constexpr int kCropLeft = 32;
    static constexpr int kCropRight = 32;
    static constexpr int kCropTop = 64;
    static constexpr int kCropBottom = 0;
    static constexpr int kCroppedWidth = kSourceWidth - kCropLeft - kCropRight;
    static constexpr int kCroppedHeight = kSourceHeight - kCropTop - kCropBottom;
    static constexpr int kDepthFrameSize =
        DepthPolicyRunner::kDepthHeight * DepthPolicyRunner::kDepthWidth;
    static constexpr int kHistorySkipFrames = 2;
    static constexpr int kHistoryStride = kHistorySkipFrames;
    static constexpr int kMaxDepthHistory =
        (DepthPolicyRunner::kHistoryLength - 1) * kHistoryStride + 1;
    static constexpr float kDepthScale = 0.001F;
    static constexpr float kDepthMinMeters = 0.2F;
    static constexpr float kDepthMaxMeters = 3.0F;
    static constexpr float kMinValidFraction = 0.05F;

    using DepthFrame = std::array<float, kDepthFrameSize>;

    /**
     * @brief Latest-frame-only, non-blocking UDP debug transport.
     *
     * The ROS callback only quantizes and enqueues a packet. A separate worker
     * performs sendto(MSG_DONTWAIT), so a slow or unreachable receiver cannot
     * build up a backlog or wait for DDS reliability acknowledgements.
     */
    class DepthUdpSender {
    private:
        static constexpr std::uint16_t kProtocolVersion = 1;
        static constexpr std::uint16_t kEncodingUint16Millimeters = 1;

#pragma pack(push, 1)
        struct PacketHeader {
            std::array<char, 4> magic{};
            std::uint16_t version = 0;
            std::uint16_t header_bytes = 0;
            std::uint32_t sequence = 0;
            std::uint64_t timestamp_ns = 0;
            std::uint16_t width = 0;
            std::uint16_t height = 0;
            std::uint16_t encoding = 0;
            std::uint16_t payload_bytes = 0;
            std::uint32_t reserved = 0;
        };
#pragma pack(pop)

        struct Packet {
            PacketHeader header{};
            std::array<std::uint16_t, kDepthFrameSize> depth_mm{};
        };

        static_assert(sizeof(PacketHeader) == 32, "Unexpected UDP header layout");
        static_assert(sizeof(Packet) == sizeof(PacketHeader) + kDepthFrameSize * sizeof(std::uint16_t),
                      "Unexpected UDP packet layout");

    public:
        DepthUdpSender() = default;
        ~DepthUdpSender() { Stop(); }

        DepthUdpSender(const DepthUdpSender&) = delete;
        DepthUdpSender& operator=(const DepthUdpSender&) = delete;

        bool Start(const std::string& target_ip, int port, double rate_hz) {
            if (port <= 0 || port > 65535 || !std::isfinite(rate_hz) || rate_hz < 0.0) {
                return false;
            }

            const int socket_fd = socket(AF_INET, SOCK_DGRAM, 0);
            if (socket_fd < 0) {
                return false;
            }

            sockaddr_in destination{};
            destination.sin_family = AF_INET;
            destination.sin_port = htons(static_cast<std::uint16_t>(port));
            if (inet_pton(AF_INET, target_ip.c_str(), &destination.sin_addr) != 1) {
                close(socket_fd);
                return false;
            }

            socket_fd_ = socket_fd;
            destination_ = destination;
            min_interval_ = rate_hz > 0.0
                ? std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                    std::chrono::duration<double>(1.0 / rate_hz))
                : std::chrono::steady_clock::duration::zero();
            {
                std::lock_guard<std::mutex> lock(mutex_);
                stop_requested_ = false;
                has_pending_packet_ = false;
            }
            worker_ = std::thread(&DepthUdpSender::Run, this);
            return true;
        }

        void Stop() {
            {
                std::lock_guard<std::mutex> lock(mutex_);
                stop_requested_ = true;
            }
            condition_.notify_one();
            if (worker_.joinable()) {
                worker_.join();
            }
            if (socket_fd_ >= 0) {
                close(socket_fd_);
                socket_fd_ = -1;
            }
            std::lock_guard<std::mutex> lock(mutex_);
            has_pending_packet_ = false;
        }

        void Publish(const std_msgs::msg::Header& ros_header, const float* latest_frame) {
            const auto now = std::chrono::steady_clock::now();
            {
                std::lock_guard<std::mutex> lock(mutex_);
                if (socket_fd_ < 0 || stop_requested_ || now - last_enqueue_time_ < min_interval_) {
                    return;
                }
                last_enqueue_time_ = now;
            }

            Packet packet{};
            packet.header.magic = {'D', 'R', 'D', '1'};
            packet.header.version = kProtocolVersion;
            packet.header.header_bytes = sizeof(PacketHeader);
            packet.header.width = DepthPolicyRunner::kDepthWidth;
            packet.header.height = DepthPolicyRunner::kDepthHeight;
            packet.header.encoding = kEncodingUint16Millimeters;
            packet.header.payload_bytes = sizeof(packet.depth_mm);
            const std::int64_t timestamp_ns = rclcpp::Time(ros_header.stamp).nanoseconds();
            packet.header.timestamp_ns = timestamp_ns > 0 ? static_cast<std::uint64_t>(timestamp_ns) : 0;
            for (std::size_t i = 0; i < packet.depth_mm.size(); ++i) {
                const float depth_meters = std::clamp(latest_frame[i], 0.0F, 1.0F) * kDepthMaxMeters;
                packet.depth_mm[i] = static_cast<std::uint16_t>(std::lround(depth_meters * 1000.0F));
            }

            {
                std::lock_guard<std::mutex> lock(mutex_);
                if (stop_requested_) {
                    return;
                }
                packet.header.sequence = sequence_++;
                pending_packet_ = packet;
                has_pending_packet_ = true;
            }
            condition_.notify_one();
        }

    private:
        void Run() {
            std::unique_lock<std::mutex> lock(mutex_);
            while (!stop_requested_) {
                condition_.wait(lock, [this] { return stop_requested_ || has_pending_packet_; });
                if (stop_requested_) {
                    break;
                }
                const Packet packet = pending_packet_;
                has_pending_packet_ = false;
                lock.unlock();

                const ssize_t sent_bytes = sendto(
                    socket_fd_, &packet, sizeof(packet), MSG_DONTWAIT,
                    reinterpret_cast<const sockaddr*>(&destination_), sizeof(destination_));
                (void)sent_bytes;
                lock.lock();
            }
        }

        int socket_fd_ = -1;
        sockaddr_in destination_{};
        std::thread worker_;
        std::mutex mutex_;
        std::condition_variable condition_;
        bool stop_requested_ = false;
        bool has_pending_packet_ = false;
        std::uint32_t sequence_ = 0;
        Packet pending_packet_{};
        std::chrono::steady_clock::time_point last_enqueue_time_{};
        std::chrono::steady_clock::duration min_interval_{};
    };

    std::shared_ptr<DepthPolicyRunner> policy_ptr_;
    rclcpp::Subscription<sensor_msgs::msg::Image>::SharedPtr depth_sub_;
    DepthUdpSender depth_udp_sender_;
    std::string depth_topic_;
    std::deque<DepthFrame> depth_history_;
    std::mutex depth_history_mutex_;
    std::size_t invalid_depth_msg_count_ = 0;

    UserCommand user_command_{};
    std::mutex user_command_policy_mutex_;

    std::thread run_policy_thread_;
    std::atomic<bool> start_flag_{false};

    int acc_rot_count_ = 0;
    std::vector<int> output_to_robot_idx_;
    VecXf kp_default_, kd_default_;

    void InitRbs() {
        rbs_.base_rpy.setZero();
        rbs_.base_quat.setZero();
        rbs_.base_rot_mat.setIdentity();
        rbs_.base_omega.setZero();
        rbs_.flt_base_acc_mat = Eigen::MatrixXf::Zero(20, 3);
        rbs_.flt_base_omega_mat = Eigen::MatrixXf::Zero(20, 3);
        rbs_.base_acc.setZero();
        rbs_.joint_pos = VecXf::Zero(cp_ptr_->dof_num_);
        rbs_.joint_vel = VecXf::Zero(cp_ptr_->dof_num_);
        rbs_.flt_joint_vel_mat = Eigen::MatrixXf::Zero(20, cp_ptr_->dof_num_);
        rbs_.joint_tau = VecXf::Zero(cp_ptr_->dof_num_);
    }

    void UpdateRobotObservation() {
        rbs_.base_rpy = ri_ptr_->GetImuBaseRpy();
        rbs_.base_rot_mat = RpyToRm(rbs_.base_rpy);
        rbs_.base_omega = ri_ptr_->GetImuBaseOmega();
        rbs_.base_acc = ri_ptr_->GetImuBaseAcc();
        rbs_.joint_pos = ri_ptr_->GetJointPosition();
        rbs_.joint_vel = ri_ptr_->GetJointVelocity();
        rbs_.joint_tau = ri_ptr_->GetJointTorque();

        rbs_.flt_base_acc_mat.row(acc_rot_count_) = rbs_.base_acc.transpose();
        rbs_.flt_joint_vel_mat.row(acc_rot_count_) = rbs_.joint_vel.transpose();
        rbs_.flt_base_omega_mat.row(acc_rot_count_) = rbs_.base_omega.transpose();
        acc_rot_count_ = (acc_rot_count_ + 1) % 20;
    }

    void RejectDepthImage(const std::string& reason) {
        ++invalid_depth_msg_count_;
        if (invalid_depth_msg_count_ == 1 || invalid_depth_msg_count_ % 100 == 0) {
            RCLCPP_WARN(ri_ptr_->node_->get_logger(),
                        "Rejected depth image: %s", reason.c_str());
        }
    }

    /**
     * @brief Convert one filtered 128x96 RealSense image to a normalized 16x32 frame.
     *
     * This preserves the wyw processing order: raw-depth clipping, conversion
     * to meters, crop, half-pixel bilinear resize, then division by 3 meters.
     */
    bool PreprocessDepthImage(const sensor_msgs::msg::Image& msg,
                              DepthFrame& output, std::string& reason) const {
        const bool is_z16 = msg.encoding == sensor_msgs::image_encodings::TYPE_16UC1;
        const bool is_float = msg.encoding == sensor_msgs::image_encodings::TYPE_32FC1;
        if (!is_z16 && !is_float) {
            reason = "expected encoding 16UC1 or 32FC1, received " + msg.encoding;
            return false;
        }
        if (msg.is_bigendian != 0) {
            reason = "big-endian depth images are not supported";
            return false;
        }
        if (msg.width != kSourceWidth || msg.height != kSourceHeight) {
            reason = "expected 128x96 after driver decimation, received " +
                     std::to_string(msg.width) + "x" + std::to_string(msg.height);
            return false;
        }

        const std::size_t bytes_per_pixel = is_z16 ? sizeof(std::uint16_t) : sizeof(float);
        const std::size_t row_bytes = static_cast<std::size_t>(msg.width) * bytes_per_pixel;
        const std::size_t required_bytes =
            static_cast<std::size_t>(msg.height - 1) * msg.step + row_bytes;
        if (msg.step < row_bytes || msg.data.size() < required_bytes) {
            reason = "image step or data buffer is smaller than the declared dimensions";
            return false;
        }

        const auto min_raw = static_cast<std::uint16_t>(kDepthMinMeters / kDepthScale);
        const auto max_raw = static_cast<std::uint16_t>(kDepthMaxMeters / kDepthScale);
        std::array<float, kCroppedWidth * kCroppedHeight> cropped{};
        std::size_t valid_pixels = 0;
        for (int y = 0; y < kCroppedHeight; ++y) {
            const std::uint8_t* row =
                msg.data.data() + static_cast<std::size_t>(kCropTop + y) * msg.step;
            for (int x = 0; x < kCroppedWidth; ++x) {
                float meters = kDepthMinMeters;
                if (is_z16) {
                    std::uint16_t raw = 0;
                    std::memcpy(&raw, row + static_cast<std::size_t>(kCropLeft + x) * sizeof(raw),
                                sizeof(raw));
                    if (raw != 0) ++valid_pixels;
                    const std::uint16_t clipped = std::clamp(raw, min_raw, max_raw);
                    meters = static_cast<float>(clipped) * kDepthScale;
                } else {
                    float raw = 0.0F;
                    std::memcpy(&raw, row + static_cast<std::size_t>(kCropLeft + x) * sizeof(raw),
                                sizeof(raw));
                    if (std::isfinite(raw) && raw > 0.0F) {
                        ++valid_pixels;
                        meters = std::clamp(raw, kDepthMinMeters, kDepthMaxMeters);
                    }
                }
                cropped[static_cast<std::size_t>(y) * kCroppedWidth + x] = meters;
            }
        }

        const float valid_fraction = static_cast<float>(valid_pixels) /
                                     static_cast<float>(cropped.size());
        if (valid_pixels == 0 || valid_fraction < kMinValidFraction) {
            reason = "crop contains insufficient nonzero depth measurements";
            return false;
        }

        for (int y = 0; y < DepthPolicyRunner::kDepthHeight; ++y) {
            const double sy = std::clamp(
                (static_cast<double>(y) + 0.5) * kCroppedHeight /
                    DepthPolicyRunner::kDepthHeight - 0.5,
                0.0, static_cast<double>(kCroppedHeight - 1));
            const int y0 = static_cast<int>(sy);
            const int y1 = std::min(y0 + 1, kCroppedHeight - 1);
            const double wy = sy - y0;
            for (int x = 0; x < DepthPolicyRunner::kDepthWidth; ++x) {
                const double sx = std::clamp(
                    (static_cast<double>(x) + 0.5) * kCroppedWidth /
                        DepthPolicyRunner::kDepthWidth - 0.5,
                    0.0, static_cast<double>(kCroppedWidth - 1));
                const int x0 = static_cast<int>(sx);
                const int x1 = std::min(x0 + 1, kCroppedWidth - 1);
                const double wx = sx - x0;
                const double a = cropped[y0 * kCroppedWidth + x0] * (1.0 - wx) +
                                 cropped[y0 * kCroppedWidth + x1] * wx;
                const double b = cropped[y1 * kCroppedWidth + x0] * (1.0 - wx) +
                                 cropped[y1 * kCroppedWidth + x1] * wx;
                const float resized = static_cast<float>(a * (1.0 - wy) + b * wy);
                output[y * DepthPolicyRunner::kDepthWidth + x] = resized / kDepthMaxMeters;
            }
        }
        return true;
    }

    /** @brief Build from a 15-frame buffer at oldest-to-newest indices 0,2,...,14. */
    void HandleDepthImage(const sensor_msgs::msg::Image::ConstSharedPtr msg) {
        std::lock_guard<std::mutex> lock(depth_history_mutex_);
        DepthFrame frame{};
        std::string reason;
        if (!PreprocessDepthImage(*msg, frame, reason)) {
            RejectDepthImage(reason);
            return;
        }
        invalid_depth_msg_count_ = 0;

        depth_history_.push_back(frame);
        if (depth_history_.size() > kMaxDepthHistory) {
            depth_history_.pop_front();
        }
        if (depth_history_.size() < kMaxDepthHistory) {
            return;
        }

        std::array<float, DepthPolicyRunner::kDepthSize> tensor{};
        const std::size_t latest = depth_history_.size() - 1;
        for (int frame_idx = 0; frame_idx < DepthPolicyRunner::kHistoryLength; ++frame_idx) {
            const std::size_t history_idx = latest -
                (DepthPolicyRunner::kHistoryLength - 1 - frame_idx) * kHistoryStride;
            std::copy(depth_history_[history_idx].begin(), depth_history_[history_idx].end(),
                      tensor.begin() + frame_idx * kDepthFrameSize);
        }
        policy_ptr_->SetDepthObservation(tensor.data(), tensor.size());
        PublishLatestDepthInputUdp(msg->header, tensor);
    }

    void PublishLatestDepthInputUdp(
        const std_msgs::msg::Header& header,
        const std::array<float, DepthPolicyRunner::kDepthSize>& tensor) {
        // Debug transport contains only the latest frame; the policy still
        // consumes the complete eight-frame tensor above.
        const float* latest_frame = tensor.data() +
            (DepthPolicyRunner::kHistoryLength - 1) * kDepthFrameSize;
        depth_udp_sender_.Publish(header, latest_frame);
    }

    static std::vector<int> BuildOutputToRobotIdx() {
        const std::vector<std::string> robot_order = {
            "waist_z_joint", "waist_x_joint", "waist_y_joint",
            "left_shoulder_y_joint", "left_shoulder_x_joint", "left_shoulder_z_joint",
            "left_elbow_joint", "left_wrist_z_joint", "left_wrist_y_joint", "left_wrist_x_joint",
            "right_shoulder_y_joint", "right_shoulder_x_joint", "right_shoulder_z_joint",
            "right_elbow_joint", "right_wrist_z_joint", "right_wrist_y_joint", "right_wrist_x_joint",
            "left_hip_y_joint", "left_hip_x_joint", "left_hip_z_joint",
            "left_knee_joint", "left_ankle_y_joint", "left_ankle_x_joint",
            "right_hip_y_joint", "right_hip_x_joint", "right_hip_z_joint",
            "right_knee_joint", "right_ankle_y_joint", "right_ankle_x_joint",
            "neck_z_joint", "neck_y_joint"
        };
        const std::vector<std::string> output_order = {
            "waist_z_joint",
            "left_shoulder_y_joint", "left_shoulder_x_joint", "left_shoulder_z_joint",
            "left_elbow_joint",
            "right_shoulder_y_joint", "right_shoulder_x_joint", "right_shoulder_z_joint",
            "right_elbow_joint",
            "left_hip_y_joint", "left_hip_x_joint", "left_hip_z_joint",
            "left_knee_joint", "left_ankle_y_joint", "left_ankle_x_joint",
            "right_hip_y_joint", "right_hip_x_joint", "right_hip_z_joint",
            "right_knee_joint", "right_ankle_y_joint", "right_ankle_x_joint"
        };

        std::unordered_map<std::string, int> idx_map;
        for (int i = 0; i < static_cast<int>(robot_order.size()); ++i) {
            idx_map[robot_order[i]] = i;
        }
        std::vector<int> perm;
        perm.reserve(output_order.size());
        for (const auto& name : output_order) {
            perm.push_back(idx_map.at(name));
        }
        return perm;
    }

    void BuildDefaultPD() {
        const int n = cp_ptr_->dof_num_;
        kp_default_ = VecXf::Zero(n);
        kd_default_ = VecXf::Zero(n);
        kp_default_ << cp_ptr_->waist_kp_, cp_ptr_->arm_kp_, cp_ptr_->arm_kp_,
                       cp_ptr_->leg_kp_, cp_ptr_->leg_kp_, cp_ptr_->neck_kp_;
        kd_default_ << cp_ptr_->waist_kd_, cp_ptr_->arm_kd_, cp_ptr_->arm_kd_,
                       cp_ptr_->leg_kd_, cp_ptr_->leg_kd_, cp_ptr_->neck_kd_;
    }

    MatXf MapToJointCommand(const MatXf& res) const {
        MatXf joint_cmd = MatXf::Zero(cp_ptr_->dof_num_, 5);
        joint_cmd.col(0) = kp_default_;
        joint_cmd.col(2) = kd_default_;
        for (int i = 0; i < static_cast<int>(output_to_robot_idx_.size()); ++i) {
            const int robot_idx = output_to_robot_idx_[i];
            joint_cmd.row(robot_idx) = res.row(i);
        }
        return joint_cmd;
    }

    bool IsReadyToSwitch() {
        if (std::fabs(user_command_.forward_vel_scale) > 0.01f ||
            std::fabs(user_command_.side_vel_scale) > 0.01f ||
            std::fabs(user_command_.turning_vel_scale) > 0.01f) {
            std::cout << "[SWITCH] velocity command not zero, cannot switch" << std::endl;
            return false;
        }
        const Vec3f rpy = ri_ptr_->GetImuBaseRpy();
        if (std::fabs(rpy(0)) > 0.15f || std::fabs(rpy(1)) > 0.15f) {
            std::cout << "[SWITCH] body posture unstable, cannot switch" << std::endl;
            return false;
        }
        const float max_vel = ri_ptr_->GetJointVelocity().cwiseAbs().maxCoeff();
        if (max_vel > 1.0f) {
            std::cout << "[SWITCH] joint velocity too high (" << max_vel
                      << "), cannot switch" << std::endl;
            return false;
        }
        return true;
    }

    void PolicyRunner() {
        int run_cnt_record = -1;
        while (start_flag_.load(std::memory_order_acquire)) {
            UserCommand user_command_tmp;
            {
                std::lock_guard<std::mutex> lock(user_command_policy_mutex_);
                std::memcpy(&user_command_tmp, &user_command_, sizeof(UserCommand));
            }

            const int current_run_cnt = state_run_cnt_.load(std::memory_order_relaxed);
            if (current_run_cnt - run_cnt_record >= policy_ptr_->decimation_) {
                run_cnt_record = current_run_cnt;

                // Never infer with a missing model or an uninitialized depth tensor.
                if (!policy_ptr_->IsSessionReady() || !policy_ptr_->HasDepthObservation()) {
                    std::this_thread::sleep_for(std::chrono::microseconds(100));
                    continue;
                }

                RobotBasicState robot_state_snapshot;
                {
                    std::lock_guard<std::mutex> lock(rbs_mutex_);
                    robot_state_snapshot = rbs_;
                }
                // Disabled for camera-only testing on the real robot.
                auto ra = policy_ptr_->GetRobotAction(robot_state_snapshot, user_command_tmp);
                ri_ptr_->SetJointCommand(MapToJointCommand(ra.ConvertToMat()));
            }
            std::this_thread::sleep_for(std::chrono::microseconds(100));
        }
    }

public:
    RLControlDepthState(const RobotName& robot_name, const std::string& state_name,
                        std::shared_ptr<ControllerData> data_ptr)
        : StateBase(robot_name, state_name, data_ptr) {
        output_to_robot_idx_ = BuildOutputToRobotIdx();
        BuildDefaultPD();

        const std::string policy_path = ri_ptr_->node_->declare_parameter<std::string>(
            "depth_policy_path", "");
        depth_topic_ = ri_ptr_->node_->declare_parameter<std::string>(
            "depth_image_topic", "/camera1/camera1/depth/image_rect_raw");
        const std::string depth_udp_target = ri_ptr_->node_->declare_parameter<std::string>(
            "depth_debug_udp_target", "10.21.33.101");
        const int depth_udp_port = ri_ptr_->node_->declare_parameter<int>(
            "depth_debug_udp_port", 5005);
        // Zero disables rate limiting; positive values set an optional output cap.
        const double depth_udp_rate_hz = ri_ptr_->node_->declare_parameter<double>(
            "depth_debug_udp_rate_hz", 0.0);
        policy_ptr_ = std::make_shared<DepthPolicyRunner>("depth", robot_name, policy_path);
        policy_ptr_->SetCmdMaxVel(Vec3f(0.9f, 0.45f, 1.0f));
        policy_ptr_->DisplayPolicyInfo();
        InitRbs();

        const auto depth_qos = rclcpp::QoS(rclcpp::KeepLast(1)).best_effort();
        depth_sub_ = ri_ptr_->node_->create_subscription<sensor_msgs::msg::Image>(
            depth_topic_, depth_qos,
            std::bind(&RLControlDepthState::HandleDepthImage, this, std::placeholders::_1));
        std::cout << "[depth] image topic: " << depth_topic_ << std::endl;
        if (!depth_udp_target.empty()) {
            if (depth_udp_sender_.Start(depth_udp_target, depth_udp_port, depth_udp_rate_hz)) {
                std::cout << "[depth] UDP debug target: " << depth_udp_target << ":" << depth_udp_port;
                if (depth_udp_rate_hz > 0.0) {
                    std::cout << ", rate limit: " << depth_udp_rate_hz << " Hz" << std::endl;
                } else {
                    std::cout << ", rate: unlimited" << std::endl;
                }
            } else {
                std::cerr << "[depth] failed to initialize UDP debug target: " << depth_udp_target
                          << ":" << depth_udp_port << std::endl;
            }
        }
    }

    ~RLControlDepthState() {
        depth_udp_sender_.Stop();
        start_flag_.store(false, std::memory_order_release);
        if (run_policy_thread_.joinable()) {
            run_policy_thread_.join();
        }
    }

    void OnEnter() override {
        state_run_cnt_.store(-1, std::memory_order_relaxed);
        {
            std::lock_guard<std::mutex> lock(rbs_mutex_);
            UpdateRobotObservation();
        }
        {
            std::lock_guard<std::mutex> lock(user_command_policy_mutex_);
            policy_ptr_->OnEnter();
            std::memcpy(&user_command_, uc_ptr_->GetUserCommand(), sizeof(UserCommand));
        }
        motion_state_store_->SetState(RobotMotionState::RLControlDepth);
        start_flag_.store(true, std::memory_order_release);
        run_policy_thread_ = std::thread(std::bind(&RLControlDepthState::PolicyRunner, this));
        std::cout << "[depth] waiting for a valid [8,16,32] depth observation" << std::endl;
    }

    void OnExit() override {
        start_flag_.store(false, std::memory_order_release);
        if (run_policy_thread_.joinable()) {
            run_policy_thread_.join();
        }
        policy_ptr_->OnExit();
        state_run_cnt_.store(-1, std::memory_order_relaxed);
    }

    void Run() override {
        {
            std::lock_guard<std::mutex> lock(rbs_mutex_);
            UpdateRobotObservation();
        }
        state_run_cnt_.fetch_add(1, std::memory_order_relaxed);
        {
            std::lock_guard<std::mutex> lock(user_command_policy_mutex_);
            std::memcpy(&user_command_, uc_ptr_->GetUserCommand(), sizeof(UserCommand));
        }
    }

    StateName GetNextStateName() override {
        std::lock_guard<std::mutex> lock(user_command_policy_mutex_);
        if (user_command_.safe_control_mode != 0 ||
            user_command_.target_mode == uint8_t(RobotMotionState::JointDamping)) {
            return StateName::kJointDamping;
        }
        if (user_command_.target_mode == uint8_t(RobotMotionState::RLControlAMP)) {
            if (IsReadyToSwitch()) {
                std::cout << "[SWITCH] Depth -> AMP (direct)" << std::endl;
                return StateName::kRLControlAMP;
            }
            user_command_.target_mode = uint8_t(RobotMotionState::RLControlDepth);
            uc_ptr_->GetUserCommand()->target_mode = uint8_t(RobotMotionState::RLControlDepth);
        }
        return StateName::kRLControlDepth;
    }
};

}  // namespace deep_robotics::dr02_pro
