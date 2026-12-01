#pragma once

#include <glm/glm.hpp>

glm::mat4 buildPerspective(float fovRadians, float aspect, float nearPlane, float farPlane);
