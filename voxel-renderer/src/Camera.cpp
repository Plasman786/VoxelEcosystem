#include "voxel_renderer/Camera.hpp"

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace voxel_renderer {

Camera::Camera(glm::vec3 position) : position_(position) { updateVectors(); }

glm::mat4 Camera::viewMatrix() const {
    return glm::lookAt(position_, position_ + front_, up_);
}

glm::mat4 Camera::projectionMatrix(float aspectRatio, float nearPlane, float farPlane) const {
    if (!std::isfinite(aspectRatio) || !std::isfinite(nearPlane) || !std::isfinite(farPlane) ||
        !(aspectRatio > 0.0f) || !(nearPlane > 0.0f) || !(farPlane > nearPlane)) {
        throw std::invalid_argument("camera projection parameters must be finite and valid");
    }
    return glm::perspective(glm::radians(zoomDegrees_), aspectRatio, nearPlane, farPlane);
}

void Camera::processKeyboard(CameraMovement direction, float deltaSeconds) {
    if (!std::isfinite(deltaSeconds) || deltaSeconds < 0.0f)
        throw std::invalid_argument("delta time must be finite and non-negative");
    const float velocity = movementSpeed_ * std::min(deltaSeconds, 0.25f);
    switch (direction) {
    case CameraMovement::Forward:  position_ += front_ * velocity; break;
    case CameraMovement::Backward: position_ -= front_ * velocity; break;
    case CameraMovement::Left:     position_ -= right_ * velocity; break;
    case CameraMovement::Right:    position_ += right_ * velocity; break;
    case CameraMovement::Up:       position_ += worldUp_ * velocity; break;
    case CameraMovement::Down:     position_ -= worldUp_ * velocity; break;
    }
}

void Camera::processMouseMovement(float xOffset, float yOffset) {
    if (!std::isfinite(xOffset) || !std::isfinite(yOffset))
        throw std::invalid_argument("mouse offsets must be finite");
    yawDegrees_ += xOffset * mouseSensitivity_;
    pitchDegrees_ = glm::clamp(pitchDegrees_ + yOffset * mouseSensitivity_, -89.0f, 89.0f);
    updateVectors();
}

void Camera::processScroll(float yOffset) {
    if (!std::isfinite(yOffset)) throw std::invalid_argument("scroll offset must be finite");
    zoomDegrees_ = glm::clamp(zoomDegrees_ - yOffset, 1.0f, 90.0f);
}

void Camera::setPosition(glm::vec3 position) {
    if (!std::isfinite(position.x) || !std::isfinite(position.y) ||
        !std::isfinite(position.z)) {
        throw std::invalid_argument("camera position must be finite");
    }
    position_ = position;
}

void Camera::setMovementSpeed(float speed) {
    if (!std::isfinite(speed) || !(speed > 0.0f))
        throw std::invalid_argument("camera movement speed must be finite and positive");
    movementSpeed_ = speed;
}
void Camera::setMouseSensitivity(float sensitivity) {
    if (!std::isfinite(sensitivity) || !(sensitivity > 0.0f))
        throw std::invalid_argument("mouse sensitivity must be finite and positive");
    mouseSensitivity_ = sensitivity;
}

void Camera::updateVectors() {
    const float yaw = glm::radians(yawDegrees_);
    const float pitch = glm::radians(pitchDegrees_);
    glm::vec3 front;
    front.x = std::cos(yaw) * std::cos(pitch);
    front.y = std::sin(pitch);
    front.z = std::sin(yaw) * std::cos(pitch);
    front_ = glm::normalize(front);
    right_ = glm::normalize(glm::cross(front_, worldUp_));
    up_ = glm::normalize(glm::cross(right_, front_));
}

} // namespace voxel_renderer
