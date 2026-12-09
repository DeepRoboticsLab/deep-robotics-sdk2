/**
 * @file developer_mode_example.cpp
 * @brief Developer mode enter and exit example.
 * @author DEEPRobotics
 * @date 2026-08-13
 *
 * @copyright Copyright (c) 2026 DEEPRobotics
 *
 */
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <future>
#include <iostream>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include "drdds/srv/std_srv_string.hpp"
#include "nlohmann/json.hpp"
#include "rclcpp/rclcpp.hpp"
#include "std_msgs/msg/string.hpp"

namespace {

enum class DeveloperMode : uint32_t {
    HighLevel = 0,  // High-level motion control.
    UpperBody = 1,  // Upper-body joint control.
    WholeBody = 2,  // Whole-body joint control.
};

constexpr auto kServiceTimeout = std::chrono::seconds(5);
constexpr auto kStatusTimeout = std::chrono::seconds(10);

/**
 * @brief Return the display name of a developer control mode.
 * @param mode Developer control mode.
 * @return Mode name used in logs.
 */
const char* ModeName(DeveloperMode mode) {
    switch (mode) {
        case DeveloperMode::HighLevel:
            return "high_level";
        case DeveloperMode::UpperBody:
            return "upper_body";
        case DeveloperMode::WholeBody:
            return "whole_body";
        default:
            return "unknown";
    }
}

/**
 * @brief Print command-line usage.
 * @param program Program name.
 */
void PrintUsage(const char* program) {
    std::cerr << "Usage:\n"
              << "  " << program
              << " high_level   Enter Developer Mode (High-Level) or return to High-Level\n"
              << "  " << program
              << " upper_body   Switch to Upper-Body Joint Control Mode (requires High-Level + RLControl)\n"
              << "  " << program
              << " whole_body   Switch to Whole-Body Joint Control Mode (requires High-Level + Idle)\n"
              << "  " << program
              << " exit         Exit Developer Mode to Normal Mode (requires High-Level)\n";
}

}  // namespace

/**
 * @brief Switch real-robot Developer Mode using /DEVELOPER_MODE and /DEVELOPER_MODE_STATUS.
 */
class DeveloperModeExample : public rclcpp::Node {
public:
    /**
     * @brief Create the /DEVELOPER_MODE service client and /DEVELOPER_MODE_STATUS subscriber.
     */
    DeveloperModeExample() : Node("developer_mode_example") {
        developer_mode_client_ = create_client<drdds::srv::StdSrvString>("/DEVELOPER_MODE");
        developer_mode_status_sub_ = create_subscription<std_msgs::msg::String>(
            "/DEVELOPER_MODE_STATUS", 10,
            std::bind(&DeveloperModeExample::HandleDeveloperModeStatus, this, std::placeholders::_1));
    }

    /**
     * @brief Enter Developer Mode (default High-Level) or return to High-Level from a low-level mode.
     * @return true if the transition succeeds or is cancelled by the user; false on error or timeout.
     */
    bool EnterHighLevelMode() {
        bool enabled = false;
        DeveloperMode mode = DeveloperMode::HighLevel;
        if (!GetDeveloperModeStatus(enabled, mode)) {
            return false;
        }

        if (!enabled) {
            RCLCPP_INFO(get_logger(), "Entering Developer Mode (High-Level)");
            const nlohmann::json enable_command = {
                {"Action", "enable"},
            };
            if (!CallDeveloperMode(enable_command.dump()) ||
                !WaitForDeveloperMode(true, DeveloperMode::HighLevel)) {
                return false;
            }
            RCLCPP_INFO(get_logger(), "High-Level Development Mode is ready");
            return true;
        }

        if (mode == DeveloperMode::HighLevel) {
            RCLCPP_INFO(get_logger(), "Already in High-Level Development Mode");
            return true;
        }

        if (mode == DeveloperMode::WholeBody) {
            RCLCPP_WARN(get_logger(),
                        "Returning from Whole-Body mode will trigger JointDamping and transition to Idle");
            std::cout << "The robot will enter JointDamping and may lose active support. "
                         "Provide fall protection before continuing.\n"
                      << "Enter yes to continue, or enter anything else to cancel: ";
            std::string confirmation;
            if (!std::getline(std::cin, confirmation) || confirmation != "yes") {
                RCLCPP_INFO(get_logger(), "Cancelled; remaining in Whole-Body Development Mode");
                return true;
            }
        } else if (mode == DeveloperMode::UpperBody) {
            RCLCPP_INFO(get_logger(), "Returning from Upper-Body mode to High-Level (RLControl)");
        }

        const nlohmann::json set_mode_command = {
            {"Action", "set_mode"},
            {"Mode", static_cast<uint32_t>(DeveloperMode::HighLevel)},
        };
        if (!CallDeveloperMode(set_mode_command.dump()) ||
            !WaitForDeveloperMode(true, DeveloperMode::HighLevel)) {
            return false;
        }

        if (mode == DeveloperMode::WholeBody) {
            RCLCPP_INFO(get_logger(),
                        "Returned to High-Level Development Mode; the robot transitions through JointDamping "
                        "to Idle (check with motion_info_example)");
        } else {
            RCLCPP_INFO(get_logger(), "High-Level Development Mode is ready");
        }
        return true;
    }

    /**
     * @brief Switch from High-Level to Upper-Body Joint Control Mode (requires RLControl).
     * @return true when Upper-Body mode is active; false on error or timeout.
     */
    bool EnterUpperBodyMode() {
        RCLCPP_INFO(get_logger(), "Switching to Upper-Body Joint Control Mode");
        const nlohmann::json set_mode_command = {
            {"Action", "set_mode"},
            {"Mode", static_cast<uint32_t>(DeveloperMode::UpperBody)},
            {"Frequency", 500},
        };
        if (!CallDeveloperMode(set_mode_command.dump()) ||
            !WaitForDeveloperMode(true, DeveloperMode::UpperBody)) {
            return false;
        }
        RCLCPP_INFO(get_logger(), "Upper-Body Joint Control Mode is ready");
        return true;
    }

    /**
     * @brief Switch from High-Level to Whole-Body Joint Control Mode (requires Idle).
     * @return true when Whole-Body mode is active; false on error or timeout.
     */
    bool EnterWholeBodyMode() {
        RCLCPP_INFO(get_logger(), "Switching to Whole-Body Joint Control Mode");
        const nlohmann::json set_mode_command = {
            {"Action", "set_mode"},
            {"Mode", static_cast<uint32_t>(DeveloperMode::WholeBody)},
            {"Frequency", 500},
        };
        if (!CallDeveloperMode(set_mode_command.dump()) ||
            !WaitForDeveloperMode(true, DeveloperMode::WholeBody)) {
            return false;
        }
        RCLCPP_INFO(get_logger(), "Whole-Body Joint Control Mode is ready");
        return true;
    }

    /**
     * @brief Exit Developer Mode to Normal Mode (requires High-Level).
     * @return true when Developer Mode is disabled; false on error or timeout.
     */
    bool ExitDeveloperMode() {
        RCLCPP_INFO(get_logger(), "Exiting Developer Mode");
        const nlohmann::json disable_command = {
            {"Action", "disable"},
        };
        if (!CallDeveloperMode(disable_command.dump()) ||
            !WaitForDeveloperMode(false, DeveloperMode::HighLevel)) {
            return false;
        }
        RCLCPP_INFO(get_logger(), "Developer Mode exited");
        return true;
    }

private:
    using DeveloperModeService = drdds::srv::StdSrvString;

    /**
     * @brief Cache the latest developer-mode status reported by robot-server.
     * @param msg JSON status from /DEVELOPER_MODE_STATUS.
     */
    void HandleDeveloperModeStatus(const std_msgs::msg::String::SharedPtr msg) {
        try {
            const auto status = nlohmann::json::parse(msg->data);
            if (!status.contains("Enabled") || !status.contains("Mode") ||
                !status["Enabled"].is_boolean() || !status["Mode"].is_number_unsigned()) {
                RCLCPP_WARN(get_logger(), "Invalid /DEVELOPER_MODE_STATUS fields");
                return;
            }

            {
                std::lock_guard<std::mutex> lock(status_mutex_);
                developer_mode_status_received_ = true;
                developer_mode_enabled_ = status["Enabled"].get<bool>();
                developer_mode_ = static_cast<DeveloperMode>(status["Mode"].get<uint32_t>());
            }
            status_cv_.notify_all();
        } catch (const nlohmann::json::exception& error) {
            RCLCPP_WARN(get_logger(), "Invalid /DEVELOPER_MODE_STATUS JSON: %s", error.what());
        }
    }

    /**
     * @brief Print an actionable hint for a non-success /DEVELOPER_MODE response.
     * @param result Response result string returned by robot-server.
     */
    void LogResultHint(const std::string& result) const {
        if (result == "enable_developer_first") {
            RCLCPP_ERROR(get_logger(), "Hint: run 'high_level' first to enter Developer Mode");
        } else if (result == "exit_current_mode_first") {
            RCLCPP_ERROR(get_logger(), "Hint: run 'high_level' first to return to High-Level Development Mode");
        } else if (result == "wait_rl_control") {
            RCLCPP_ERROR(get_logger(),
                         "Hint: Upper-Body mode requires RLControl; stand up via gamepad or use "
                         "motion_state_example (0x20006 -> 0x11) first");
        } else if (result == "wait_idle") {
            RCLCPP_ERROR(get_logger(), "Hint: Whole-Body mode requires Idle; ensure the robot is in Idle state first");
        } else if (result == "operation_not_allowed") {
            RCLCPP_ERROR(get_logger(),
                         "Hint: ensure the robot is awake and not in low-power mode, or return to High-Level "
                         "before changing frequency");
        } else if (result == "busy") {
            RCLCPP_ERROR(get_logger(), "Hint: another mode transition is in progress; retry shortly");
        }
    }

    /**
     * @brief Send one JSON command to /DEVELOPER_MODE.
     * @param command Service request JSON.
     * @return true when robot-server returns success.
     */
    bool CallDeveloperMode(const std::string& command) {
        if (!developer_mode_client_->wait_for_service(kServiceTimeout)) {
            RCLCPP_ERROR(get_logger(), "Service /DEVELOPER_MODE is not available");
            return false;
        }

        RCLCPP_INFO(get_logger(), "Calling /DEVELOPER_MODE: %s", command.c_str());
        auto request = std::make_shared<DeveloperModeService::Request>();
        request->command = command;
        auto future = developer_mode_client_->async_send_request(request);
        if (future.wait_for(kServiceTimeout) != std::future_status::ready) {
            RCLCPP_ERROR(get_logger(), "Timed out calling /DEVELOPER_MODE: %s", command.c_str());
            return false;
        }

        const auto response = future.get();
        if (response->result != "success") {
            RCLCPP_ERROR(get_logger(), "/DEVELOPER_MODE result: %s", response->result.c_str());
            LogResultHint(response->result);
            return false;
        }
        RCLCPP_INFO(get_logger(), "/DEVELOPER_MODE result: success");
        return true;
    }

    /**
     * @brief Wait until /DEVELOPER_MODE_STATUS reports the expected state.
     * @param expected_enabled Expected outer developer-mode state.
     * @param expected_mode Expected developer control mode.
     * @return true when the expected status is observed before timeout.
     */
    bool WaitForDeveloperMode(bool expected_enabled, DeveloperMode expected_mode) {
        const auto deadline = std::chrono::steady_clock::now() + kStatusTimeout;
        while (rclcpp::ok() && std::chrono::steady_clock::now() < deadline) {
            std::unique_lock<std::mutex> lock(status_mutex_);
            if (status_cv_.wait_for(lock, std::chrono::milliseconds(100), [&] {
                    return developer_mode_status_received_ && developer_mode_enabled_ == expected_enabled &&
                           developer_mode_ == expected_mode;
                })) {
                RCLCPP_INFO(get_logger(), "Developer mode status: enabled=%s mode=%s (%u)",
                            expected_enabled ? "true" : "false", ModeName(expected_mode),
                            static_cast<uint32_t>(expected_mode));
                return true;
            }
        }
        RCLCPP_ERROR(get_logger(), "Timed out waiting for developer mode: enabled=%s mode=%s (%u)",
                     expected_enabled ? "true" : "false", ModeName(expected_mode),
                     static_cast<uint32_t>(expected_mode));
        return false;
    }
    /**
     * @brief Read the latest developer-mode status from /DEVELOPER_MODE_STATUS.
     * @param enabled Output outer developer-mode state.
     * @param mode Output current developer control mode.
     * @return true after a valid status has been received.
     */
    bool GetDeveloperModeStatus(bool& enabled, DeveloperMode& mode) {
        const auto deadline = std::chrono::steady_clock::now() + kStatusTimeout;
        while (rclcpp::ok() && std::chrono::steady_clock::now() < deadline) {
            std::unique_lock<std::mutex> lock(status_mutex_);
            if (status_cv_.wait_for(lock, std::chrono::milliseconds(100), [&] {
                    return developer_mode_status_received_;
                })) {
                enabled = developer_mode_enabled_;
                mode = developer_mode_;
                RCLCPP_INFO(get_logger(), "Current developer mode: enabled=%s mode=%s (%u)",
                            enabled ? "true" : "false", ModeName(mode), static_cast<uint32_t>(mode));
                return true;
            }
        }
        RCLCPP_ERROR(get_logger(), "Timed out waiting for /DEVELOPER_MODE_STATUS");
        return false;
    }
    rclcpp::Client<DeveloperModeService>::SharedPtr developer_mode_client_;
    rclcpp::Subscription<std_msgs::msg::String>::SharedPtr developer_mode_status_sub_;

    std::mutex status_mutex_;
    std::condition_variable status_cv_;
    bool developer_mode_status_received_ = false;
    bool developer_mode_enabled_ = false;
    DeveloperMode developer_mode_ = DeveloperMode::HighLevel;
};

int main(int argc, char* argv[]) {
    if (argc != 2) {
        PrintUsage(argv[0]);
        return 1;
    }

    const std::string command = argv[1];
    rclcpp::init(argc, argv);
    auto node = std::make_shared<DeveloperModeExample>();
    rclcpp::executors::SingleThreadedExecutor executor;
    executor.add_node(node);
    std::thread spin_thread([&executor] { executor.spin(); });

    bool success = false;
    if (command == "high_level") {
        success = node->EnterHighLevelMode();
    } else if (command == "upper_body") {
        success = node->EnterUpperBodyMode();
    } else if (command == "whole_body") {
        success = node->EnterWholeBodyMode();
    } else if (command == "exit") {
        success = node->ExitDeveloperMode();
    } else {
        PrintUsage(argv[0]);
    }

    executor.cancel();
    rclcpp::shutdown();
    if (spin_thread.joinable()) {
        spin_thread.join();
    }
    return success ? 0 : 1;
}
