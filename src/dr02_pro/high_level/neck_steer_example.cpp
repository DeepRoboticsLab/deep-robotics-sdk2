/**
 * @file neck_steer_example.cpp
 * @brief High-level neck steer command example.
 * @author DEEPRobotics
 * @date 2026-12-10
 *
 * @copyright Copyright (c) 2026 DEEPRobotics
 *
 */
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <thread>

#include "drdds/msg/steer.hpp"
#include "rclcpp/rclcpp.hpp"

namespace {

/**
 * @brief Wait briefly for a matching subscriber.
 * @param node ROS node that owns the publisher.
 * @param publisher Publisher to check for subscriptions.
 * @return true if a subscriber is discovered; false on timeout or shutdown.
 */
bool WaitForSubscriber(const rclcpp::Node::SharedPtr& node,
                       const std::shared_ptr<rclcpp::PublisherBase>& publisher) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (rclcpp::ok() && publisher->get_subscription_count() == 0 &&
           std::chrono::steady_clock::now() < deadline) {
        rclcpp::spin_some(node);
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    return publisher->get_subscription_count() > 0;
}

/**
 * @brief Print command-line usage.
 * @param program Program name.
 */
void PrintUsage(const char* program) {
    std::cerr << "Usage:\n"
              << "  " << program << " <yaw> <pitch>\n"
              << "\n"
              << "Parameters (normalized range [-1.0, 1.0]):\n"
              << "  yaw    Left (+) / Right (-), default +/-45 deg\n"
              << "  pitch  Down (+) / Up (-), default +/-20 deg\n"
              << "\n"
              << "High-level neck control only; in low-level modes, control neck joints via /JOINTS_CMD.\n";
}

/**
 * @brief Parse a normalized command value in [-1.0, 1.0].
 * @param text Input command-line string.
 * @param value Parsed normalized value.
 * @return true if parsing succeeds; false otherwise.
 */
bool ParseNormalizedValue(const char* text, float& value) {
    if (text == nullptr || text[0] == '\0') {
        return false;
    }
    errno = 0;
    char* end = nullptr;
    const float parsed = std::strtof(text, &end);
    if (errno != 0 || end == text || *end != '\0' || !std::isfinite(parsed) ||
        parsed < -1.0f || parsed > 1.0f) {
        return false;
    }
    value = parsed;
    return true;
}

}  // namespace

int main(int argc, char* argv[]) {
    if (argc != 3) {
        PrintUsage(argv[0]);
        return 1;
    }

    float yaw = 0.0f;
    float pitch = 0.0f;
    if (!ParseNormalizedValue(argv[1], yaw)) {
        std::cerr << "Invalid yaw value: " << argv[1] << "\n";
        PrintUsage(argv[0]);
        return 1;
    }
    if (!ParseNormalizedValue(argv[2], pitch)) {
        std::cerr << "Invalid pitch value: " << argv[2] << "\n";
        PrintUsage(argv[0]);
        return 1;
    }

    rclcpp::init(argc, argv);
    auto node = std::make_shared<rclcpp::Node>("neck_steer_example");
    auto publisher = node->create_publisher<drdds::msg::Steer>("/NECK_STEER", 10);

    if (!WaitForSubscriber(node, publisher)) {
        RCLCPP_ERROR(node->get_logger(), "No subscriber found on /NECK_STEER within 2 seconds");
        rclcpp::shutdown();
        return 1;
    }

    drdds::msg::Steer msg;
    msg.header.frame_id = 0;
    msg.header.stamp = node->now();
    msg.data.x = 0.0f;
    msg.data.y = 0.0f;
    msg.data.z = 0.0f;
    msg.data.roll = 0.0f;
    msg.data.pitch = pitch;
    msg.data.yaw = yaw;
    publisher->publish(msg);
    std::this_thread::sleep_for(std::chrono::seconds(1));

    RCLCPP_INFO(node->get_logger(), "Published /NECK_STEER yaw=%.3f pitch=%.3f", yaw, pitch);
    rclcpp::shutdown();
    return 0;
}
