/**
 * @file depth_policy_runner.hpp
 * @brief ONNX policy runner with proprioceptive history and depth-image inputs.
 * @author DEEPRobotics
 * @date 2026-10-19
 *
 * @copyright Copyright (c) 2026 DEEPRobotics
 */
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

#include <onnxruntime_cxx_api.h>

#include "policy_runner_base.hpp"

namespace deep_robotics::dr02_pro {

/**
 * @brief Depth policy runner using obs[N,576] and depth[N,8,16,32].
 *
 * The 576-dim proprioceptive input follows Isaac Lab ObsGroup flattening:
 * each observation term keeps its own 8-frame history, then terms are
 * concatenated in the configured order. The depth input is supplied by the
 * environment as normalized float frames and is passed to ONNX unchanged.
 */
class DepthPolicyRunner : public PolicyRunnerBase {
public:
    static constexpr int kActionDim = 21;
    static constexpr int kHistoryLength = 8;
    static constexpr int kDepthHeight = 16;
    static constexpr int kDepthWidth = 32;
    static constexpr int kDepthSize = kHistoryLength * kDepthHeight * kDepthWidth;
    static constexpr int kPolicyInputDim = 576;

private:
    // Control parameters, expressed in policy_order.
    VecXf kp_, kd_;
    VecXf dof_pos_default_;
    Vec3f max_cmd_vel_;
    VecXf action_scale_;
    VecXf action_min_, action_max_;

    // Per-term history offsets in the flattened 576-dim observation.
    static constexpr int kBaseAngVelOffset = 0;
    static constexpr int kProjectedGravityOffset = 24;
    static constexpr int kVelocityCommandsOffset = 48;
    static constexpr int kJointPosOffset = 72;
    static constexpr int kJointVelOffset = 240;
    static constexpr int kActionsOffset = 408;

    VecXf observation_history_;
    VecXf action_, last_action_;
    VecXf obs_joint_pos_, obs_joint_vel_;

    std::array<float, kDepthSize> depth_observation_{};
    mutable std::mutex depth_mutex_;
    bool depth_ready_ = false;

    std::vector<int> robot_to_policy_idx_;
    std::vector<int> policy_to_output_idx_;
    std::vector<int> policy_to_arm_idx_;

    Ort::SessionOptions session_options_;
    Ort::Session session_{nullptr};
    Ort::MemoryInfo memory_info_{nullptr};
    Ort::Env env_;
    std::vector<Ort::Value> ort_inputs_;

    const char* input_names_[2] = {"obs", "depth"};
    const char* output_names_[1] = {"actions"};

    /**
     * @brief Append one term to its independent FIFO history.
     *
     * Histories are ordered oldest to newest. This produces term-major
     * flattening, matching history_length=8 and flatten_history_dim=True.
     */
    template <typename Derived>
    void AppendObservationTerm(int offset, const Eigen::MatrixBase<Derived>& term) {
        const int term_dim = static_cast<int>(term.size());
        auto history = observation_history_.segment(offset, kHistoryLength * term_dim);
        history.head((kHistoryLength - 1) * term_dim) =
            history.segment(term_dim, (kHistoryLength - 1) * term_dim).eval();
        history.tail(term_dim) = term;
    }

    /** @brief Convert the current policy action to AMP-compatible output order. */
    RobotAction MakeRobotAction() {
        const VecXf action_norm = action_.cwiseProduct(action_scale_);

        RobotAction ra;
        ra.goal_joint_pos.setZero(kActionDim);
        ra.goal_joint_vel.setZero(kActionDim);
        ra.tau_ff.setZero(kActionDim);
        ra.kp.setZero(kActionDim);
        ra.kd.setZero(kActionDim);
        for (int i = 0; i < kActionDim; ++i) {
            const int policy_idx = policy_to_output_idx_[i];
            ra.goal_joint_pos(i) = action_norm(policy_idx) + dof_pos_default_(policy_idx);
            ra.kp(i) = kp_(policy_idx);
            ra.kd(i) = kd_(policy_idx);
        }

        // Match the AMP arm transition behavior during the first 100 steps.
        if (run_cnt_ < 100) {
            for (int i = 0; i < 8; ++i) {
                const int arm_idx = policy_to_arm_idx_[i];
                float delta = dof_pos_default_(arm_idx) - obs_joint_pos_(arm_idx);
                if (std::fabs(delta) > 0.01f) {
                    delta = Sign(delta) * 0.01f;
                }
                ra.goal_joint_pos(1 + i) = obs_joint_pos_(arm_idx) + delta;
            }
        }
        return ra;
    }

public:
    /**
     * @brief Construct the depth policy runner.
     * @param policy_name Name used for logging.
     * @param robot_name Robot identifier.
     * @param policy_path Optional ONNX path; defaults to policy/depth_policy.onnx.
     */
    DepthPolicyRunner(const std::string& policy_name, RobotName robot_name,
                      const std::string& policy_path = "")
        : PolicyRunnerBase(policy_name, robot_name) {
        kp_ = VecXf::Zero(kActionDim);
        kp_ << 250.0, 250.0, 180.0, 250.0, 100.0, 40.0,
               250.0, 250.0, 180.0, 250.0, 100.0, 40.0,
               150.0,
               100.0, 100.0, 100.0, 100.0,
               100.0, 100.0, 100.0, 100.0;
        kd_ = VecXf::Zero(kActionDim);
        kd_ << 6., 6., 4., 6., 2.5, 1.0,
               6., 6., 4., 6., 2.5, 1.0,
               3.0,
               2.5, 2.5, 2.5, 2.5,
               2.5, 2.5, 2.5, 2.5;

        const std::vector<std::string> robot_order = {
            "waist_z_joint", "waist_x_joint", "waist_y_joint",
            "left_shoulder_y_joint", "left_shoulder_x_joint", "left_shoulder_z_joint",
            "left_elbow_joint", "left_wrist_z_joint", "left_wrist_y_joint", "left_wrist_x_joint",
            "right_shoulder_y_joint", "right_shoulder_x_joint", "right_shoulder_z_joint",
            "right_elbow_joint", "right_wrist_z_joint", "right_wrist_y_joint", "right_wrist_x_joint",
            "left_hip_y_joint", "left_hip_x_joint", "left_hip_z_joint",
            "left_knee_joint", "left_ankle_y_joint", "left_ankle_x_joint",
            "right_hip_y_joint", "right_hip_x_joint", "right_hip_z_joint",
            "right_knee_joint", "right_ankle_y_joint", "right_ankle_x_joint"
        };
        const std::vector<std::string> policy_order = {
            "left_hip_y_joint", "left_hip_x_joint", "left_hip_z_joint",
            "left_knee_joint", "left_ankle_y_joint", "left_ankle_x_joint",
            "right_hip_y_joint", "right_hip_x_joint", "right_hip_z_joint",
            "right_knee_joint", "right_ankle_y_joint", "right_ankle_x_joint",
            "waist_z_joint",
            "left_shoulder_y_joint", "left_shoulder_x_joint", "left_shoulder_z_joint",
            "left_elbow_joint",
            "right_shoulder_y_joint", "right_shoulder_x_joint", "right_shoulder_z_joint",
            "right_elbow_joint"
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
        const std::vector<std::string> arm_joints_order = {
            "left_shoulder_y_joint", "left_shoulder_x_joint", "left_shoulder_z_joint",
            "left_elbow_joint",
            "right_shoulder_y_joint", "right_shoulder_x_joint", "right_shoulder_z_joint",
            "right_elbow_joint"
        };

        robot_to_policy_idx_ = GeneratePermutation(robot_order, policy_order);
        policy_to_output_idx_ = GeneratePermutation(policy_order, output_order);
        policy_to_arm_idx_ = GeneratePermutation(policy_order, arm_joints_order);

        decimation_ = 10;

        dof_pos_default_.setZero(kActionDim);
        dof_pos_default_ << -0.1, 0., 0., 0.24, -0.15, 0.,
                            -0.1, 0., 0., 0.24, -0.15, 0.,
                            0.,
                            0., 0.15, 0., 1.35,
                            0., -0.15, 0., 1.35;
        action_scale_.setZero(kActionDim);
        action_scale_ << 0.25, 0.25, 0.25, 0.25, 0.25, 0.25,
                         0.25, 0.25, 0.25, 0.25, 0.25, 0.25,
                         0.25,
                         0.25, 0.25, 0.25, 0.25,
                         0.25, 0.25, 0.25, 0.25;
        action_min_ = VecXf::Constant(kActionDim, -10.0f);
        action_max_ = VecXf::Constant(kActionDim, 10.0f);
        max_cmd_vel_.setZero();

        observation_history_.setZero(kPolicyInputDim);
        action_.setZero(kActionDim);
        last_action_.setZero(kActionDim);
        obs_joint_pos_.setZero(kActionDim);
        obs_joint_vel_.setZero(kActionDim);
        depth_observation_.fill(0.0f);

        session_options_.SetIntraOpNumThreads(1);
        session_options_.SetGraphOptimizationLevel(ORT_ENABLE_ALL);
        ort_inputs_.reserve(2);
        env_ = Ort::Env(ORT_LOGGING_LEVEL_ERROR, policy_name_.data());
        memory_info_ = Ort::MemoryInfo::CreateCpu(OrtAllocatorType::OrtArenaAllocator,
                                                  OrtMemType::OrtMemTypeDefault);

        std::string resolved_path = policy_path;
        if (resolved_path.empty()) {
            const std::filesystem::path base = std::filesystem::path(__FILE__).parent_path();
            resolved_path = (base / ".." / "policy" / "depth_policy.onnx").lexically_normal().string();
        }
        try {
            session_ = Ort::Session(env_, resolved_path.c_str(), session_options_);
            std::cout << "[depth] loaded policy: " << resolved_path << std::endl;
        } catch (const std::exception& e) {
            std::cerr << "[depth] error loading policy " << resolved_path << "\n" << e.what() << std::endl;
        }
    }

    ~DepthPolicyRunner() override {
        std::cout << "DepthPolicyRunner " << policy_name_ << " destroyed" << std::endl;
    }

    void DisplayPolicyInfo() override {
        std::cout << policy_name_ << " network info" << std::endl;
        std::cout << "obs   : [1, " << kPolicyInputDim << "]" << std::endl;
        std::cout << "depth : [1, " << kHistoryLength << ", " << kDepthHeight
                  << ", " << kDepthWidth << "]" << std::endl;
        std::cout << "action: [1, " << kActionDim << "]" << std::endl;
        std::cout << "dof   : " << dof_pos_default_.transpose() << std::endl;
        std::cout << "kp    : " << kp_.transpose() << std::endl;
        std::cout << "kd    : " << kd_.transpose() << std::endl;
        std::cout << "max_v : " << max_cmd_vel_.transpose() << std::endl;
    }

    void OnEnter() override {
        action_.setZero();
        last_action_.setZero();
        obs_joint_pos_.setZero();
        obs_joint_vel_.setZero();
        observation_history_.setZero();
        cmd_vel_input_.setZero();
        run_cnt_ = 0;
        {
            std::lock_guard<std::mutex> lock(depth_mutex_);
            depth_observation_.fill(0.0f);
            depth_ready_ = false;
        }
        std::cout << "[depth policy runner] on enter" << std::endl;
    }

    void OnExit() override {}

    /**
     * @brief Set an already processed depth tensor in NCHW order without N.
     *
     * The input must contain exactly 8*16*32 floats ordered as [8,16,32].
     * Values are copied verbatim; no quantization, resizing or normalization
     * is performed. Frames must already include the configured delay/sampling.
     *
     * @return true when the tensor size is valid and the snapshot was stored.
     */
    bool SetDepthObservation(const float* data, std::size_t size) {
        if (data == nullptr || size != static_cast<std::size_t>(kDepthSize)) {
            return false;
        }
        std::lock_guard<std::mutex> lock(depth_mutex_);
        std::copy(data, data + kDepthSize, depth_observation_.begin());
        depth_ready_ = true;
        return true;
    }

    bool SetDepthObservation(const std::vector<float>& data) {
        return SetDepthObservation(data.data(), data.size());
    }

    bool HasDepthObservation() const {
        std::lock_guard<std::mutex> lock(depth_mutex_);
        return depth_ready_;
    }

    bool IsSessionReady() const { return static_cast<bool>(session_); }

    /**
     * @brief Build observations and run one depth-policy inference.
     *
     * Observation scales: base_ang_vel=0.25, joint_vel=0.05; projected
     * gravity, velocity commands, relative joint positions and actions use 1.
     */
    RobotAction GetRobotAction(const RobotBasicState& ro, const UserCommand& uc) override {
        Vec3f user_cmd_vel(uc.forward_vel_scale, uc.side_vel_scale, uc.turning_vel_scale);
        if (uc.forward_vel_scale < 0.0f) {
            user_cmd_vel[0] = 0.6f * uc.forward_vel_scale;
        }

        Vec3f vel_delta = user_cmd_vel - cmd_vel_input_;
        vel_delta_const_ << 0.02, 0.02, 0.08;
        for (int i = 0; i < 3; ++i) {
            if (std::fabs(vel_delta(i)) > vel_delta_const_(i)) {
                vel_delta(i) = Sign(vel_delta(i)) * vel_delta_const_(i);
            }
        }
        const Vec3f previous_velocity_commands = cmd_vel_input_.cwiseProduct(max_cmd_vel_);
        cmd_vel_input_ += vel_delta;
        const Vec3f velocity_commands = cmd_vel_input_.cwiseProduct(max_cmd_vel_);
        if ((velocity_commands - previous_velocity_commands).norm() > 1e-6F) {
            std::cout << "[depth] velocity command [x, y, yaw]: "
                      << velocity_commands.transpose() << std::endl;
        }
        const Vec3f base_ang_vel = ro.base_omega * 0.25f;
        const Vec3f projected_gravity = ro.base_rot_mat.transpose() * Vec3f(0.0f, 0.0f, -1.0f);

        for (int i = 0; i < kActionDim; ++i) {
            obs_joint_pos_(i) = ro.joint_pos(robot_to_policy_idx_[i]);
            obs_joint_vel_(i) = ro.joint_vel(robot_to_policy_idx_[i]);
        }
        const VecXf joint_pos_rel = obs_joint_pos_ - dof_pos_default_;
        const VecXf joint_vel_scaled = obs_joint_vel_ * 0.05f;

        AppendObservationTerm(kBaseAngVelOffset, base_ang_vel);
        AppendObservationTerm(kProjectedGravityOffset, projected_gravity);
        AppendObservationTerm(kVelocityCommandsOffset, velocity_commands);
        AppendObservationTerm(kJointPosOffset, joint_pos_rel);
        AppendObservationTerm(kJointVelOffset, joint_vel_scaled);
        AppendObservationTerm(kActionsOffset, last_action_);

        std::array<float, kDepthSize> depth_snapshot{};
        {
            std::lock_guard<std::mutex> lock(depth_mutex_);
            if (!depth_ready_) {
                action_.setZero();
                last_action_.setZero();
                return MakeRobotAction();
            }
            depth_snapshot = depth_observation_;
        }

        if (!session_) {
            action_.setZero();
            last_action_.setZero();
            return MakeRobotAction();
        }

        try {
            const std::vector<int64_t> obs_shape = {1, kPolicyInputDim};
            const std::vector<int64_t> depth_shape = {1, kHistoryLength, kDepthHeight, kDepthWidth};
            auto obs_tensor = Ort::Value::CreateTensor<float>(
                memory_info_, observation_history_.data(), observation_history_.size(),
                obs_shape.data(), obs_shape.size());
            auto depth_tensor = Ort::Value::CreateTensor<float>(
                memory_info_, depth_snapshot.data(), depth_snapshot.size(),
                depth_shape.data(), depth_shape.size());

            ort_inputs_.clear();
            ort_inputs_.push_back(std::move(obs_tensor));
            ort_inputs_.push_back(std::move(depth_tensor));
            auto output_tensors = session_.Run(
                Ort::RunOptions{nullptr}, input_names_, ort_inputs_.data(), ort_inputs_.size(),
                output_names_, 1);

            if (output_tensors.empty() ||
                output_tensors[0].GetTensorTypeAndShapeInfo().GetElementCount() != kActionDim) {
                throw std::runtime_error("depth policy output must contain exactly 21 actions");
            }
            const float* policy_output = output_tensors[0].GetTensorData<float>();
            const Eigen::Map<const VecXf> action_output(policy_output, kActionDim);
            action_ = action_output.cwiseMax(action_min_).cwiseMin(action_max_);
            if (!action_.allFinite()) {
                std::cerr << "[depth] action contains non-finite values, using zeros" << std::endl;
                action_.setZero();
            }
        } catch (const std::exception& e) {
            std::cerr << "[depth] inference failed: " << e.what() << std::endl;
            action_.setZero();
        }

        last_action_ = action_;
        ++run_cnt_;
        return MakeRobotAction();
    }

    void SetCmdMaxVel(const Vec3f& vel) {
        for (int i = 0; i < 3; ++i) {
            if (vel(i) < 0.0f) {
                std::cerr << policy_name_ << " max_vel " << i << " set error" << std::endl;
            }
        }
        max_cmd_vel_ = vel;
    }

    Vec3f GetCmdMaxVel() const { return max_cmd_vel_; }

    static std::vector<int> GeneratePermutation(
        const std::vector<std::string>& from,
        const std::vector<std::string>& to,
        int default_index = 0) {
        std::unordered_map<std::string, int> idx_map;
        for (int i = 0; i < static_cast<int>(from.size()); ++i) {
            idx_map[from[i]] = i;
        }
        std::vector<int> perm;
        perm.reserve(to.size());
        for (const auto& name : to) {
            const auto it = idx_map.find(name);
            perm.push_back(it != idx_map.end() ? it->second : default_index);
        }
        return perm;
    }

};

}  // namespace deep_robotics::dr02_pro
