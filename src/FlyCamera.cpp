#include <FlyCamera.hpp>

#include <algorithm>

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <imgui.h>

#define SENSITIVITY 45.0f
#define SCROLL_SENSITIVITY 1.0f

#define FOV glm::radians(80.0f)

static constexpr float Z_NEAR = 0.1f;
static constexpr float Z_FAR = 2500.0f;

static double scrollDelta;
static void scrollCallback(GLFWwindow* window, double xOffset, double yOffset) {
    scrollDelta += yOffset;
}

static bool flyCamFocused = false;
static void focusCallback(GLFWwindow* window, int focused) {
    ImGuiIO& io = ImGui::GetIO();
    if (io.WantCaptureMouse || io.WantCaptureKeyboard || focused == GLFW_FALSE) {
        glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
        flyCamFocused = false;
    }
}

static void mouseCallback(GLFWwindow* window, int button, int action, int mods) {
    ImGuiIO& io = ImGui::GetIO();
    if (io.WantCaptureMouse || io.WantCaptureKeyboard || glfwGetWindowAttrib(window, GLFW_FOCUSED) == GLFW_FALSE) return;
    glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
    flyCamFocused = true;

    int windowWidth, windowHeight;
    glfwGetWindowSize(window, &windowWidth, &windowHeight);

    double windowCenterX = (double) windowWidth / 2.0;
    double windowCenterY = (double) windowHeight / 2.0;

    glfwSetCursorPos(window, windowCenterX, windowCenterY);
}

FlyCamera::FlyCamera(GLFWwindow* window, glm::vec3 startPos) : window(window), pos(startPos) {
    if (glfwRawMouseMotionSupported()) {
        glfwSetInputMode(window, GLFW_RAW_MOUSE_MOTION, GLFW_TRUE);
    }

    glfwSetWindowFocusCallback(window, focusCallback);
    glfwSetMouseButtonCallback(window, mouseCallback);
    // glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);

    int windowWidth, windowHeight;
    glfwGetWindowSize(window, &windowWidth, &windowHeight);

    double windowCenterX = (double) windowWidth / 2.0;
    double windowCenterY = (double) windowHeight / 2.0;

    glfwSetCursorPos(window, windowCenterX, windowCenterY);

    lastTime = glfwGetTime();

    glfwSetScrollCallback(window, scrollCallback);

    _bindSetLayout = dvk::BindSetLayout::Create(GetDevice())
        .SetLabel("[Camera] Bind Set Layout")
        .AddEntry(0)
            .SetType(vk::DescriptorType::eUniformBuffer)
            .SetStage(vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment | vk::ShaderStageFlagBits::eCompute)
            .FinishEntry()
        .Build();

    _uniformBuffer = dvk::Buffer::Create(GetDevice())
        .SetLabel("[Camera] Uniform Buffer")
        .SetSize(sizeof(CameraUniforms))
        .SetUsage(vk::BufferUsageFlagBits::eUniformBuffer)
        .EnableCopyToAndFlush()
        .Build<FRAMES_IN_FLIGHT>();

    _bindSet = dvk::BindSet::Create<FRAMES_IN_FLIGHT>(GetDevice(), GetBindPool(), _bindSetLayout, "[Camera] Bind Set");
    for (uint32_t i = 0; i < FRAMES_IN_FLIGHT; i++) {
        dvk::Binder()
            .BindBuffer(0)
                .SetBuffer(_uniformBuffer[i])
                .SetBufferType(vk::DescriptorType::eUniformBuffer)
                .FinishBuffer()
            .Update(_bindSet[i]);
    }

    tick();
}

void FlyCamera::Tick() {
    if (!flyCamFocused || glfwGetWindowAttrib(window, GLFW_FOCUSED) == GLFW_FALSE) return;
    if (glfwGetKey(window, GLFW_KEY_ESCAPE)) {
        glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);

        int windowWidth, windowHeight;
        glfwGetWindowSize(window, &windowWidth, &windowHeight);

        double windowCenterX = (double) windowWidth / 2.0;
        double windowCenterY = (double) windowHeight / 2.0;

        glfwSetCursorPos(window, windowCenterX, windowCenterY);

        flyCamFocused = false;
        return;
    }

    tick();
}

void FlyCamera::UpdateUniforms(uint32_t frameIndex) {
    CameraUniforms uniforms {
        .viewProjMat = projMat * viewMat,
        .projMat = projMat,
        .viewMat = viewMat,
        .viewPos = pos,
    };
    _uniformBuffer[frameIndex]->CopyToAndFlush(&uniforms);
}

glm::vec3 FlyCamera::GetPos() const { return pos; }
glm::vec3 FlyCamera::GetForward() const { return forward; }
glm::vec3 FlyCamera::GetRight() const { return right; }
glm::vec3 FlyCamera::GetUp() const { return up; }
glm::mat4 FlyCamera::GetProjMat() const { return projMat; }
glm::mat4 FlyCamera::GetViewMat() const { return viewMat; }
float FlyCamera::GetZNear() const { return Z_NEAR; }
float FlyCamera::GetZFar() const { return Z_FAR; }
float FlyCamera::GetFovRad() const { return FOV; }
float FlyCamera::GetAspectRatio() const { return aspectRatio; }

dvk::BindSetLayout::Ref FlyCamera::GetLayout() {
    return _bindSetLayout;
}

void FlyCamera::Bind(uint32_t binding, dvk::CommandBuffer& commandBuffer, uint32_t frameIndex) {
    commandBuffer.SetBindSet(binding, _bindSet[frameIndex]);
}

void FlyCamera::tick() {
    double time = glfwGetTime();
    double dt = time - lastTime;
    lastTime = time;

    int windowWidth, windowHeight;
    glfwGetWindowSize(window, &windowWidth, &windowHeight);
    aspectRatio = (float)windowWidth / (float)windowHeight;

    double windowCenterX = (double)windowWidth / 2.0;
    double windowCenterY = (double)windowHeight / 2.0;

    double mousePosX, mousePosY;
    glfwGetCursorPos(window, &mousePosX, &mousePosY);
    float mouseDeltaX = (float)(mousePosX - windowCenterX);
    float mouseDeltaY = (float)(mousePosY - windowCenterY);

    glfwSetCursorPos(window, windowCenterX, windowCenterY);

    const float sensitivity = SENSITIVITY / 800.0f;
    pitch = std::clamp(pitch - mouseDeltaY * sensitivity, -89.9f, 89.9f);
    yaw += mouseDeltaX * sensitivity;

    speed = std::clamp(speed + (float)scrollDelta * SCROLL_SENSITIVITY, 0.1f, 9999999.9f);

    glm::vec3 moveInput(0.0f);
    if (glfwGetKey(window, GLFW_KEY_W)) moveInput.z += 1.0f;
    if (glfwGetKey(window, GLFW_KEY_S)) moveInput.z -= 1.0f;
    if (glfwGetKey(window, GLFW_KEY_D)) moveInput.x += 1.0f;
    if (glfwGetKey(window, GLFW_KEY_A)) moveInput.x -= 1.0f;
    if (glfwGetKey(window, GLFW_KEY_UP)) moveInput.z -= 1.0f;
    if (glfwGetKey(window, GLFW_KEY_DOWN)) moveInput.z += 1.0f;
    if (glfwGetKey(window, GLFW_KEY_RIGHT)) moveInput.x += 1.0f;
    if (glfwGetKey(window, GLFW_KEY_LEFT)) moveInput.x -= 1.0f;
    if (moveInput != glm::vec3(0.0f)) {
        moveInput = glm::normalize(moveInput);
    }

    if (glfwGetKey(window, GLFW_KEY_X)) yaw = 0.0f;
    if (glfwGetKey(window, GLFW_KEY_Z)) yaw = 90.0f;
    if (glfwGetKey(window, GLFW_KEY_Y)) pitch = 89.9f;

    forward.x = std::cos(glm::radians(pitch)) * std::cos(glm::radians(yaw));
    forward.y = std::sin(glm::radians(pitch));
    forward.z = std::cos(glm::radians(pitch)) * std::sin(glm::radians(yaw));
    if (forward != glm::vec3(0.0f)) {
        forward = glm::normalize(forward);
    }

    right = glm::normalize(glm::cross(forward, glm::vec3(0.0f, 1.0f, 0.0f)));
    up = glm::normalize(glm::cross(right, forward));

    glm::vec3 moveDir = right * moveInput.x + forward * moveInput.z;
    if (glfwGetKey(window, GLFW_KEY_SPACE) || glfwGetKey(window, GLFW_KEY_E)) moveDir.y += 1.0f;
    if (glfwGetKey(window, GLFW_KEY_LEFT_CONTROL) || glfwGetKey(window, GLFW_KEY_Q)) moveDir.y -= 1.0f;
    if (moveDir != glm::vec3(0.0f)) {
        moveDir = glm::normalize(moveDir);
    }

    const float sprintMultiplier = 2.5f;
    float sprint = glfwGetKey(window, GLFW_KEY_LEFT_SHIFT) ? sprintMultiplier : 1.0f;
    pos += moveDir * speed * sprint * (float)dt;

    viewMat = glm::lookAt(pos, pos + forward, glm::vec3(0.0f, 1.0f, 0.0f));
    projMat = glm::perspectiveRH_ZO(FOV, aspectRatio, Z_NEAR, Z_FAR);

    scrollDelta = 0.0;
}
