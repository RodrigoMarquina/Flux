#include "projection.h"

glm::mat4 buildPerspective(float fovRadians, float aspect, float nearPlane, float farPlane){
    glm::mat4 matrix(0.0f);
    float d = 1.0f / glm::tan(fovRadians / 2.0f);
    matrix[0][0] = d / aspect;
    matrix[1][1] = d;
    matrix[2][2] = farPlane / (nearPlane - farPlane);
    matrix[3][2] = farPlane * nearPlane / (nearPlane - farPlane);
    matrix[2][3] = -1.0f;
    return matrix;
}