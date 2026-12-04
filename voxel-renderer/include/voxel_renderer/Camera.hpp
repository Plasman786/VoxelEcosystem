#pragma once

#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

namespace voxel_renderer {

enum class CameraMovement { Forward, Backward, Left, Right, Up, Down };

class Camera {
public:
    explicit Camera(glm::vec3 position = {0.0f, 0.0f, 3.0f});

    glm::mat4 viewMatrix() const;
    glm::mat4 projectionMatrix(float aspectRatio, float nearPlane = 0.1f,
                               float farPlane = 1000.0f) const;
    void processKeyboard(CameraMovement direction, float deltaSeconds);
    void processMouseMovement(float xOffset, float yOffset);
    void processScroll(float yOffset);
    void setPosition(glm::vec3 position);

    const glm::vec3& position() const noexcept { return position_; }
    const glm::vec3& front() const noexcept { return front_; }
    float zoomDegrees() const noexcept { return zoomDegrees_; }

    void setMovementSpeed(float speed);
    void setMouseSensitivity(float sensitivity);

private:
    void updateVectors();

    glm::vec3 position_;
    glm::vec3 front_{0.0f, 0.0f, -1.0f};
    glm::vec3 up_{0.0f, 1.0f, 0.0f};
    glm::vec3 right_{1.0f, 0.0f, 0.0f};
    glm::vec3 worldUp_{0.0f, 1.0f, 0.0f};
    float yawDegrees_{-90.0f};
    float pitchDegrees_{0.0f};
    float movementSpeed_{5.0f};
    float mouseSensitivity_{0.1f};
    float zoomDegrees_{45.0f};
};

} // namespace voxel_renderer
