#pragma once

#include <glm/glm.hpp>

glm::mat4 buildPerspective(float fovRadians, float aspect, float nearPlane, float farPlane);

glm::mat4 buildView(glm::vec3 eye, glm::vec3 direction, glm::vec3 worldUp);
