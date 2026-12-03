#include "projection.h"

#include <cassert>
#include <cmath>

glm::mat4 buildPerspective(float fovRadians, float aspect, float nearPlane, float farPlane){
    glm::mat4 matrix(0.0f);
    const float d = 1.0f / glm::tan(fovRadians / 2.0f);
    matrix[0][0] = d / aspect;
    matrix[1][1] = d;
    matrix[2][2] = farPlane / (nearPlane - farPlane);
    matrix[3][2] = farPlane * nearPlane / (nearPlane - farPlane);
    matrix[2][3] = -1.0f;
    matrix[1][1] *= -1;
    return matrix;
}

glm::mat4 buildView(glm::vec3 eye, glm::vec3 direction, glm::vec3 worldUp){
    assert(std::abs(glm::length(direction) - 1.0f) < 0.001f && "Direction must be 1 long.");
    glm::mat4 matrix(1.0f);
    glm::vec3 right = glm::normalize(glm::cross(direction, worldUp));
    glm::vec3 up = glm::cross(right, direction);
    glm::vec3 back = -direction;
    //Row 0
    matrix[0][0] = right.x;
    matrix[1][0] = right.y;
    matrix[2][0] = right.z;
    matrix[3][0] = -glm::dot(eye, right);
    //Row 1
    matrix[0][1] = up.x;
    matrix[1][1] = up.y;
    matrix[2][1] = up.z;
    matrix[3][1] = -glm::dot(eye, up);
    //Row 2
    matrix[0][2] = back.x;
    matrix[1][2] = back.y;
    matrix[2][2] = back.z;
    matrix[3][2] = -glm::dot(eye, back);
    //Row 3
    matrix[0][3] = 0.0f;
    matrix[1][3] = 0.0f;
    matrix[2][3] = 0.0f;
    matrix[3][3] = 1.0f;
    return matrix;
}

