#!/usr/bin/env bash
# Start the front RealSense camera and configure the depth-policy filters.
set -eo pipefail

usage() {
    cat <<'EOF'
Usage: scripts/start_depth_camera.sh <camera1_serial>

Start camera1 with the depth-policy RealSense filter configuration.
Pass the numeric serial number without the leading underscore.

Example:
  scripts/start_depth_camera.sh 342522073791

The script stays in the foreground. Press Ctrl+C to stop the camera.
EOF
}

die() { printf 'Error: %s\n' "$*" >&2; exit 1; }

[[ $# -eq 1 ]] || { usage; exit 1; }
case "$1" in
    -h|--help) usage; exit 0 ;;
esac

camera_serial=${1#_}
[[ -n "$camera_serial" ]] || die 'Camera serial number cannot be empty'
ros_setup=/opt/ros/humble/setup.bash
[[ -r "$ros_setup" ]] || die "Missing ROS 2 Humble setup: $ros_setup"

# ROS setup scripts are not guaranteed to be nounset-safe.
# shellcheck disable=SC1090
source "$ros_setup"
set -u
command -v ros2 >/dev/null 2>&1 || die 'ros2 is unavailable after sourcing ROS 2 Humble'

node_name=/camera1/camera1
launch_pid=
cleanup() {
    status=$?
    trap - EXIT INT TERM
    if [[ -n "$launch_pid" ]] && kill -0 "$launch_pid" 2>/dev/null; then
        kill -INT "$launch_pid" 2>/dev/null || true
        wait "$launch_pid" 2>/dev/null || true
    fi
    exit "$status"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

printf 'Starting camera1, serial=%s\n' "$camera_serial"
ros2 launch realsense2_camera rs_launch.py \
    camera_namespace:=camera1 \
    camera_name:=camera1 \
    serial_no:="_$camera_serial" \
    enable_color:=true \
    enable_depth:=true \
    depth_module.depth_profile:=640x480x30 \
    rgb_camera.color_profile:=640x480x30 \
    decimation_filter.enable:=true \
    decimation_filter.filter_magnitude:=5 \
    disparity_filter.enable:=false \
    spatial_filter.enable:=true \
    temporal_filter.enable:=true \
    hole_filling_filter.enable:=true &
launch_pid=$!

printf 'Waiting for the parameter interface on %s\n' "$node_name"
node_ready=false
for ((attempt = 0; attempt < 60; ++attempt)); do
    kill -0 "$launch_pid" 2>/dev/null || die 'RealSense launch exited before the node became ready'
    if timeout 3 ros2 param list "$node_name" >/dev/null 2>&1; then
        node_ready=true
        break
    fi
    sleep 0.5
done
[[ "$node_ready" == true ]] || die "Timed out waiting for $node_name"

set_filter_param() {
    local name=$1
    local value=$2
    for ((attempt = 0; attempt < 10; ++attempt)); do
        kill -0 "$launch_pid" 2>/dev/null || die "RealSense launch exited while setting $name"
        if timeout 3 ros2 param set "$node_name" "$name" "$value" >/dev/null 2>&1; then
            printf 'Set %s = %s\n' "$name" "$value"
            return 0
        fi
        sleep 0.5
    done
    die "Failed to set $name; check the installed RealSense Wrapper parameter names"
}

set_filter_param spatial_filter.filter_magnitude 2
set_filter_param spatial_filter.filter_smooth_alpha 0.5
set_filter_param spatial_filter.filter_smooth_delta 50
set_filter_param temporal_filter.filter_smooth_alpha 0.4
set_filter_param temporal_filter.filter_smooth_delta 20
set_filter_param temporal_filter.holes_fill 3
set_filter_param hole_filling_filter.holes_fill 0

printf '\nDepth camera is ready. Depth topic:\n'
printf '  /camera1/camera1/depth/image_rect_raw\n'
printf 'Press Ctrl+C to stop.\n\n'
wait "$launch_pid"
