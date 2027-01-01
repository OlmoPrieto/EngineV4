#if defined(_WIN32) || defined(__ANDROID__)
#ifdef _WIN32
#define NOMINMAX
#define GLFW_EXPOSE_NATIVE_WIN32
#define GLFW_EXPOSE_NATIVE_WGL // Required by bundled GLFW 3.1.1 glfw3native.h even when using GLFW_NO_API.
#define VK_USE_PLATFORM_WIN32_KHR
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>
#ifdef DrawText
#undef DrawText
#endif
#elif defined(__ANDROID__)
#define VK_USE_PLATFORM_ANDROID_KHR
#include <android/log.h>
#include <android/looper.h>
#include <android/native_window.h>
#include <android_native_app_glue.h>
#endif
#include <vulkan/vulkan.h>

#include "imgui.h"
#include "imgui_impl_vulkan.h"
#ifdef _WIN32
#include "imgui_impl_glfw.h"
#endif

#include "render/BindlessTable.h"
#include "render/RenderDevice.h"
#include "render/RingAllocator.h"
#include "render/Texture.h"
#include "render/Window.h"
#include "../../core/DefaultFont.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstring>
#include <deque>
#include <iostream>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <thread>
#include <unordered_map>
#include <vector>

namespace render
{
  namespace
  {
    void Check(VkResult result, const char *operation)
    {
      if (result != VK_SUCCESS)
        throw std::runtime_error(std::string(operation) + " failed (VkResult " + std::to_string(result) + ")");
    }

#if defined(_DEBUG) || (defined(__ANDROID__) && !defined(NDEBUG))
    bool HasInstanceLayer(const char *name)
    {
      uint32_t count = 0;
      Check(vkEnumerateInstanceLayerProperties(&count, nullptr), "vkEnumerateInstanceLayerProperties count");
      std::vector<VkLayerProperties> layers(count);
      Check(vkEnumerateInstanceLayerProperties(&count, layers.data()), "vkEnumerateInstanceLayerProperties list");
      return std::any_of(layers.begin(), layers.end(), [name](const VkLayerProperties &layer)
      {
        return std::strcmp(layer.layerName, name) == 0;
      });
    }

    bool HasInstanceExtension(const char *name)
    {
      uint32_t count = 0;
      Check(vkEnumerateInstanceExtensionProperties(nullptr, &count, nullptr),
            "vkEnumerateInstanceExtensionProperties count");
      std::vector<VkExtensionProperties> extensions(count);
      Check(vkEnumerateInstanceExtensionProperties(nullptr, &count, extensions.data()),
            "vkEnumerateInstanceExtensionProperties list");
      return std::any_of(extensions.begin(), extensions.end(), [name](const VkExtensionProperties &extension)
      {
        return std::strcmp(extension.extensionName, name) == 0;
      });
    }

    VKAPI_ATTR VkBool32 VKAPI_CALL ReportValidationMessage(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
                                                           VkDebugUtilsMessageTypeFlagsEXT,
                                                           const VkDebugUtilsMessengerCallbackDataEXT *data, void *)
    {
      if (severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT)
      {
        const char *pMessage = (data && data->pMessage) ? data->pMessage : "(no message)";
#ifdef __ANDROID__
        __android_log_print(ANDROID_LOG_WARN, "EngineV4Vulkan", "[Vulkan validation] %s", pMessage);
#else
        std::cerr << "[Vulkan validation] " << pMessage << '\n';
#endif
      }
      return VK_FALSE;
    }
#endif

    std::vector<uint8_t> ReadFile(const std::string &path)
    {
      std::vector<uint8_t> bytes;
      if (!ReadAssetBytes(path, bytes) || bytes.empty())
        throw std::runtime_error("Cannot open file: " + path);
      return bytes;
    }

    struct QueueFamilies
    {
      uint32_t graphics = UINT32_MAX;
      uint32_t present = UINT32_MAX;
    };

    struct Vertex
    {
      float x, y, u, v;
      float r, g, b, a;
    };

    struct TextureResource
    {
      VkImage image = VK_NULL_HANDLE;
      VkDeviceMemory memory = VK_NULL_HANDLE;
      VkImageView view = VK_NULL_HANDLE;
      VkSampler sampler = VK_NULL_HANDLE;
      VkDescriptorSet descriptor = VK_NULL_HANDLE;
      // Dear ImGui descriptor (ImGui_ImplVulkan_AddTexture); released through ImGui when the texture is retired.
      VkDescriptorSet uiDescriptor = VK_NULL_HANDLE;
      VkDescriptorPool descriptorPool = VK_NULL_HANDLE;
      VkFramebuffer framebuffer = VK_NULL_HANDLE;
      VkFormat format = VK_FORMAT_R8G8B8A8_UNORM;
      int width = 0;
      int height = 0;
      uint32_t mipLevels = 1;
      bool renderTarget = false;
      uint32_t bindlessIndex = kInvalidBindlessIndex;
    };

    struct ShaderResource
    {
      std::string vertexPath;
      std::string fragmentPath;
      std::array<VkPipeline, 3> pipelines{};
      std::array<VkPipeline, 3> targetPipelines{};
      std::array<float, 28> uniforms{};
    };

    struct PushData
    {
      float width, height, renderTargetFlip, time;
      float user[28];
    };
    static_assert(sizeof(PushData) <= 128, "PushData exceeds the Vulkan guaranteed minimum 128-byte push constant limit");

    // 3D RHI (F0-03). Buffers are host-visible/coherent and persistently mapped (rings) or filled once (static).
    struct BufferResource
    {
      VkBuffer buffer = VK_NULL_HANDLE;
      VkDeviceMemory memory = VK_NULL_HANDLE;
      void *mapped = nullptr;
      uint32_t size = 0;
      BufferUsage usage = BufferUsage::Vertex;
      bool ring = false;
      CRingAllocator allocator{};
    };

    struct Pipeline3DResource
    {
      VkPipeline pipeline = VK_NULL_HANDLE;
      PipelineDesc3D desc{};
      std::string vertexPath;
      std::string fragmentPath;
    };

    struct DepthResource
    {
      VkImage image = VK_NULL_HANDLE;
      VkDeviceMemory memory = VK_NULL_HANDLE;
      VkImageView view = VK_NULL_HANDLE;
      VkSampler sampler = VK_NULL_HANDLE;
      uint32_t bindlessIndex = kInvalidBindlessIndex;
      uint64_t textureId = 0;
    };

    struct DeferredDelete
    {
      uint64_t screenSerial = 0;
      uint64_t rtSerial = 0;
      TextureResource texture{};
      ShaderResource shader{};
      BufferResource buffer{};
      VkPipeline pipeline3d = VK_NULL_HANDLE;
    };

    class CVulkanDevice final : public IRenderDevice
    {
    public:
      ~CVulkanDevice() override
      {
        Shutdown();
      }

      bool Initialize(const WindowDesc &desc) override
      {
        try
        {
          m_windowDesc = desc;
#ifdef _WIN32
          // Keep the GLFW window free of an implicit OpenGL context; Vulkan owns all presentation resources.
          if (!glfwInit())
            throw std::runtime_error("glfwInit failed");
          m_glfwReady = true;
          glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
          glfwWindowHint(GLFW_RESIZABLE, desc.resizable ? GL_TRUE : GL_FALSE);
          m_window = glfwCreateWindow(desc.width, desc.height, desc.title, nullptr, nullptr);
          if (!m_window)
            throw std::runtime_error("glfwCreateWindow failed");
          glfwSetWindowUserPointer(m_window, this);
          glfwSetCharCallback(m_window, [](GLFWwindow *window, unsigned int codepoint)
          {
            auto *self = static_cast<CVulkanDevice *>(glfwGetWindowUserPointer(window));
            if (self && codepoint)
            {
              if (self->m_bImGuiInitialized && ImGui::GetCurrentContext() != nullptr &&
                  ImGui::GetIO().WantTextInput)
                return;
              self->m_charQueue.push_back((int)codepoint);
            }
          });
#elif defined(__ANDROID__)
          m_pAndroidApp = GetAndroidApp();
          if (!m_pAndroidApp)
            throw std::runtime_error("Android android_app pointer was not set before Vulkan initialization");
          m_bAndroidDestroyRequested = m_pAndroidApp->destroyRequested != 0;
          m_bAndroidSurfaceDirty = false;
          m_bAndroidSwapchainDirty = false;
          m_pAndroidApp->userData = this;
          m_pAndroidApp->onAppCmd = OnAndroidAppCmd;
          m_pAndroidApp->onInputEvent = OnAndroidInputEvent;
          m_pAndroidWindow = m_pAndroidApp->window;
          while (!m_pAndroidWindow && !WindowShouldClose())
            PumpAndroidEvents(true);
          if (!m_pAndroidWindow)
            throw std::runtime_error("Android native window was destroyed before Vulkan initialization");
          UpdateAndroidSafeAreaInsets();
#endif
          m_started = std::chrono::steady_clock::now();
          m_lastFrame = m_started;
          CreateInstance();
          CreateSurface();
          SelectPhysicalDevice();
          CreateLogicalDevice();
          CreateSwapchain();
          CreateImageViews();
          CreateRenderPasses();
          CreateDescriptors();
          CreatePipelineLayouts();
          CreateScreenPipelines();
          CreateTargetPipelines();
          CreateFramebuffers();
          CreateCommands();
          CreateVertexBuffers();
          CreateSync();
          CreateWhiteTexture();
          CreateDefaultFontTexture();
          Create3DResources();
          m_ready = true;
          return true;
        }
        catch (const std::exception &e)
        {
#ifdef __ANDROID__
          __android_log_print(ANDROID_LOG_ERROR, "EngineV4Vulkan", "Vulkan initialization: %s", e.what());
#else
          std::cerr << "Vulkan initialization: " << e.what() << '\n';
#endif
          Shutdown();
          return false;
        }
      }

      void WaitIdle() override
      {
        if (m_device)
          vkDeviceWaitIdle(m_device);
      }

      void Shutdown() override
      {
        // Wait before releasing objects that may still be referenced by an in-flight command buffer.
        m_ready = false;
        m_recording = false;
        m_renderTargetRecording = false;
        m_renderTargetSubmitted = false;
        m_targetFlip = false;
        m_activeCommand = VK_NULL_HANDLE;
        m_renderTargetCommand = VK_NULL_HANDLE;
        m_activeShader = 0;
        m_activeRenderTarget = 0;
        m_batchTexture = 0;
        m_vertexCount = 0;
        m_bufferOffset = 0;
        m_vertices.clear();
        m_scissors.clear();
        m_charQueue.clear();
        WaitIdle();
        ShutdownImGuiBackend();
        if (m_device)
        {
          FlushAllDeferredDeletes();
          Destroy3DResources();
          for (auto &pair : m_shaders)
            DestroyShaderResource(pair.second);
          m_shaders.clear();
          for (auto &pair : m_textures)
            DestroyTextureResource(pair.second);
          m_textures.clear();
          m_whiteTexture = {};
          m_fontTexture = {};
          for (VkDescriptorPool pool : m_descriptorPools)
            if (pool)
              vkDestroyDescriptorPool(m_device, pool, nullptr);
          m_descriptorPools.clear();
          for (uint32_t i = 0; i < kFrames; ++i)
          {
            if (m_vertexBuffers[i])
            {
              vkDestroyBuffer(m_device, m_vertexBuffers[i], nullptr);
              m_vertexBuffers[i] = VK_NULL_HANDLE;
            }
            if (m_vertexMapped[i])
            {
              vkUnmapMemory(m_device, m_vertexMemory[i]);
              m_vertexMapped[i] = nullptr;
            }
            FreeDeviceMemory(m_vertexMemory[i]);
            if (m_fences[i])
            {
              vkDestroyFence(m_device, m_fences[i], nullptr);
              m_fences[i] = VK_NULL_HANDLE;
            }
            if (m_imageAvailable[i])
            {
              vkDestroySemaphore(m_device, m_imageAvailable[i], nullptr);
              m_imageAvailable[i] = VK_NULL_HANDLE;
            }
            m_commands[i] = VK_NULL_HANDLE;
          }
          if (m_renderTargetVertexBuffer)
          {
            vkDestroyBuffer(m_device, m_renderTargetVertexBuffer, nullptr);
            m_renderTargetVertexBuffer = VK_NULL_HANDLE;
          }
          if (m_renderTargetVertexMapped)
          {
            vkUnmapMemory(m_device, m_renderTargetVertexMemory);
            m_renderTargetVertexMapped = nullptr;
          }
          FreeDeviceMemory(m_renderTargetVertexMemory);
          if (m_renderTargetFence)
          {
            vkDestroyFence(m_device, m_renderTargetFence, nullptr);
            m_renderTargetFence = VK_NULL_HANDLE;
          }
          for (VkSemaphore semaphore : m_renderFinished)
            if (semaphore)
              vkDestroySemaphore(m_device, semaphore, nullptr);
          m_renderFinished.clear();
          if (m_commandPool)
          {
            vkDestroyCommandPool(m_device, m_commandPool, nullptr);
            m_commandPool = VK_NULL_HANDLE;
          }
          for (auto fb : m_framebuffers)
            if (fb)
              vkDestroyFramebuffer(m_device, fb, nullptr);
          m_framebuffers.clear();
          if (m_trianglePipeline)
          {
            vkDestroyPipeline(m_device, m_trianglePipeline, nullptr);
            m_trianglePipeline = VK_NULL_HANDLE;
          }
          if (m_triangleLayout)
          {
            vkDestroyPipelineLayout(m_device, m_triangleLayout, nullptr);
            m_triangleLayout = VK_NULL_HANDLE;
          }
          for (auto &pipeline : m_pipelines)
          {
            if (pipeline)
              vkDestroyPipeline(m_device, pipeline, nullptr);
            pipeline = VK_NULL_HANDLE;
          }
          for (auto &pipeline : m_targetPipelines)
          {
            if (pipeline)
              vkDestroyPipeline(m_device, pipeline, nullptr);
            pipeline = VK_NULL_HANDLE;
          }
          if (m_pipelineLayout)
          {
            vkDestroyPipelineLayout(m_device, m_pipelineLayout, nullptr);
            m_pipelineLayout = VK_NULL_HANDLE;
          }
          if (m_descriptorLayout)
          {
            vkDestroyDescriptorSetLayout(m_device, m_descriptorLayout, nullptr);
            m_descriptorLayout = VK_NULL_HANDLE;
          }
          if (m_screenRenderPass)
          {
            vkDestroyRenderPass(m_device, m_screenRenderPass, nullptr);
            m_screenRenderPass = VK_NULL_HANDLE;
          }
          if (m_targetRenderPass)
          {
            vkDestroyRenderPass(m_device, m_targetRenderPass, nullptr);
            m_targetRenderPass = VK_NULL_HANDLE;
          }
          for (auto view : m_imageViews)
            if (view)
              vkDestroyImageView(m_device, view, nullptr);
          m_imageViews.clear();
          m_images.clear();
          if (m_swapchain)
          {
            vkDestroySwapchainKHR(m_device, m_swapchain, nullptr);
            m_swapchain = VK_NULL_HANDLE;
          }
          vkDestroyDevice(m_device, nullptr);
          m_device = VK_NULL_HANDLE;
          m_graphicsQueue = VK_NULL_HANDLE;
          m_presentQueue = VK_NULL_HANDLE;
          m_physical = VK_NULL_HANDLE;
          m_format = VK_FORMAT_UNDEFINED;
          m_extent = {};
          m_targetExtent = {};
          m_screenSubmitSerial = 0;
          m_completedScreenSerial = 0;
          m_rtSubmitSerial = 0;
          m_completedRtSerial = 0;
          m_liveMemoryAllocations = 0;
          m_maxMemoryAllocations = 4096;
          m_memoryWarned = false;
          for (uint64_t &serial : m_slotSerial)
            serial = 0;
        }
        if (m_surface && m_instance)
        {
          vkDestroySurfaceKHR(m_instance, m_surface, nullptr);
          m_surface = VK_NULL_HANDLE;
        }
        if (m_instance && m_debugMessenger)
        {
          auto destroyDebugMessenger = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(
              vkGetInstanceProcAddr(m_instance, "vkDestroyDebugUtilsMessengerEXT"));
          if (destroyDebugMessenger)
            destroyDebugMessenger(m_instance, m_debugMessenger, nullptr);
          m_debugMessenger = VK_NULL_HANDLE;
        }
        if (m_instance)
        {
          vkDestroyInstance(m_instance, nullptr);
          m_instance = VK_NULL_HANDLE;
        }
#ifdef _WIN32
        if (m_window)
          glfwDestroyWindow(m_window);
        m_window = nullptr;
        if (m_glfwReady)
          glfwTerminate();
        m_glfwReady = false;
#elif defined(__ANDROID__)
        if (m_pAndroidApp && m_pAndroidApp->userData == this)
        {
          m_pAndroidApp->onAppCmd = nullptr;
          m_pAndroidApp->onInputEvent = nullptr;
          m_pAndroidApp->userData = nullptr;
        }
        m_pAndroidWindow = nullptr;
        m_pAndroidApp = nullptr;
        m_bAndroidSurfaceDirty = false;
        m_bAndroidSwapchainDirty = false;
#endif
      }

      bool BeginFrame(Color clear) override
      {
        if (!m_ready || WindowShouldClose())
          return false;
        if (m_recording)
        {
          std::cerr << "[Vulkan] BeginFrame called while a render pass is already active\n";
          assert(!m_recording);
          return false;
        }
        try
        {
#ifdef _WIN32
          // Minimized windows have no drawable pixels; wait for a resize/restore event without rebuilding at 0x0.
          int framebufferWidth = 0, framebufferHeight = 0;
          glfwGetFramebufferSize(m_window, &framebufferWidth, &framebufferHeight);
          while (framebufferWidth == 0 || framebufferHeight == 0)
          {
            if (glfwWindowShouldClose(m_window))
              return false;
            glfwWaitEvents();
            glfwGetFramebufferSize(m_window, &framebufferWidth, &framebufferHeight);
          }
#elif defined(__ANDROID__)
          if (!m_pAndroidWindow)
            return false;
          if (m_bAndroidSurfaceDirty || m_bAndroidSwapchainDirty || !m_surface || !m_swapchain)
          {
            const bool bNeedSurface = m_bAndroidSurfaceDirty || !m_surface;
            m_bAndroidSurfaceDirty = false;
            m_bAndroidSwapchainDirty = false;
            if (!RecreateSwapchain(bNeedSurface))
              return false;
          }
          if (ANativeWindow_getWidth(m_pAndroidWindow) <= 0 || ANativeWindow_getHeight(m_pAndroidWindow) <= 0)
            return false;
#endif
          // The frame fence protects this slot's command buffer and mapped vertex buffer from reuse.
          const VkResult acquire = vkWaitForFences(m_device, 1, &m_fences[m_frame], VK_TRUE, UINT64_MAX);
          Check(acquire, "vkWaitForFences");
          m_completedScreenSerial = std::max(m_completedScreenSerial, m_slotSerial[m_frame]);
          CollectDeferredDeletes();
          BeginFrame3D();
          VkResult result = vkAcquireNextImageKHR(m_device, m_swapchain, UINT64_MAX, m_imageAvailable[m_frame],
                                                  VK_NULL_HANDLE, &m_imageIndex);
          if (result == VK_ERROR_OUT_OF_DATE_KHR)
          {
            RecreateSwapchain();
            return false;
          }
          if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR)
            Check(result, "vkAcquireNextImageKHR");
          if (m_imageIndex >= m_framebuffers.size())
            throw std::runtime_error("vkAcquireNextImageKHR returned an image index outside the swapchain");
          Check(vkResetCommandBuffer(m_commands[m_frame], 0), "vkResetCommandBuffer");
          VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
          Check(vkBeginCommandBuffer(m_commands[m_frame], &begin), "vkBeginCommandBuffer");
          m_activeCommand = m_commands[m_frame];
          m_targetExtent = m_extent;
          m_targetFlip = false;
          BeginPass(m_screenRenderPass, m_framebuffers[m_imageIndex], clear);
          m_recording = true;
          m_b2DPassSuspended = false;
          m_batchTexture = m_whiteTexture.id;
          m_vertexCount = 0;
          m_bufferOffset = 0;
          m_scissors.clear();
          m_cpuFrameStart = std::chrono::steady_clock::now();
          return true;
        }
        catch (const std::exception &e)
        {
#ifdef __ANDROID__
          __android_log_print(ANDROID_LOG_ERROR, "EngineV4Vulkan", "[Vulkan] BeginFrame error: %s", e.what());
#else
          std::cerr << "[Vulkan] BeginFrame error: " << e.what() << '\n';
#endif
          m_recording = false;
          m_activeCommand = VK_NULL_HANDLE;
          m_vertices.clear();
          m_vertexCount = 0;
          return false;
        }
      }

      void EndFrame() override
      {
        if (!m_recording || m_renderTargetRecording)
          return;
        try
        {
          if (m_scene3DActive)
            EndScene3D();
          if (!m_b2DPassSuspended)
          {
            Flush();
            vkCmdEndRenderPass(m_activeCommand);
          }
          m_b2DPassSuspended = false;
          Check(vkEndCommandBuffer(m_activeCommand), "vkEndCommandBuffer");
          VkPipelineStageFlags stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
          VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
          submit.waitSemaphoreCount = 1;
          submit.pWaitSemaphores = &m_imageAvailable[m_frame];
          submit.pWaitDstStageMask = &stage;
          submit.commandBufferCount = 1;
          submit.pCommandBuffers = &m_activeCommand;
          submit.signalSemaphoreCount = 1;
          // Presentation waits are keyed by swapchain image because the presentation engine owns image reuse.
          submit.pSignalSemaphores = &m_renderFinished[m_imageIndex];
          Check(vkResetFences(m_device, 1, &m_fences[m_frame]), "vkResetFences");
          Check(vkQueueSubmit(m_graphicsQueue, 1, &submit, m_fences[m_frame]), "vkQueueSubmit");
          m_slotSerial[m_frame] = ++m_screenSubmitSerial;
          VkPresentInfoKHR present{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
          present.waitSemaphoreCount = 1;
          present.pWaitSemaphores = &m_renderFinished[m_imageIndex];
          present.swapchainCount = 1;
          present.pSwapchains = &m_swapchain;
          present.pImageIndices = &m_imageIndex;
          const VkResult result = vkQueuePresentKHR(m_presentQueue, &present);
          if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR)
            RecreateSwapchain();
          else
            Check(result, "vkQueuePresentKHR");
          m_cpuFrameTimeMs =
              std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - m_cpuFrameStart).count();
          m_frame = (m_frame + 1) % kFrames;
          ThrottleFrame();
        }
        catch (const std::exception &e)
        {
#ifdef __ANDROID__
          __android_log_print(ANDROID_LOG_ERROR, "EngineV4Vulkan", "[Vulkan] EndFrame error: %s", e.what());
#else
          std::cerr << "[Vulkan] EndFrame error: " << e.what() << '\n';
#endif
        }
        m_recording = false;
        m_activeCommand = VK_NULL_HANDLE;
      }

      void DrawTriangle() override
      {
        if (!m_recording || m_scene3DActive)
          return;
        Flush();
        SetViewportAndScissor();
        vkCmdBindPipeline(m_activeCommand, VK_PIPELINE_BIND_POINT_GRAPHICS, m_trianglePipeline);
        vkCmdDraw(m_activeCommand, 3, 1, 0, 0);
      }

      bool WindowShouldClose() const override
      {
#ifdef _WIN32
        return !m_window || glfwWindowShouldClose(m_window);
#elif defined(__ANDROID__)
        return !m_pAndroidApp || m_bAndroidDestroyRequested || m_pAndroidApp->destroyRequested != 0;
#endif
      }
      void PollEvents() override
      {
        for (size_t i = 0; i < m_keyDown.size(); ++i)
          m_keyPrevious[i] = m_keyDown[i];
        for (size_t i = 0; i < m_mouseDown.size(); ++i)
          m_mousePrevious[i] = m_mouseDown[i];
#ifdef _WIN32
        glfwPollEvents();
        bool bImGuiBlocksKeyboard = false;
        if (m_bImGuiInitialized && ImGui::GetCurrentContext() != nullptr)
        {
          const ImGuiIO &rIo = ImGui::GetIO();
          bImGuiBlocksKeyboard = rIo.WantCaptureKeyboard || rIo.WantTextInput;
        }
        for (size_t i = 0; i < m_keyDown.size(); ++i)
        {
          if (bImGuiBlocksKeyboard)
          {
            m_keyDown[i] = false;
            continue;
          }
          int glfwKey = GLFW_KEY_UNKNOWN;
          switch ((Key)i)
          {
          case Key::Escape:
            glfwKey = GLFW_KEY_ESCAPE;
            break;
          case Key::Left:
            glfwKey = GLFW_KEY_LEFT;
            break;
          case Key::Right:
            glfwKey = GLFW_KEY_RIGHT;
            break;
          case Key::Backspace:
            glfwKey = GLFW_KEY_BACKSPACE;
            break;
          case Key::Delete:
            glfwKey = GLFW_KEY_DELETE;
            break;
          case Key::LeftControl:
            glfwKey = GLFW_KEY_LEFT_CONTROL;
            break;
          case Key::RightControl:
            glfwKey = GLFW_KEY_RIGHT_CONTROL;
            break;
          case Key::V:
            glfwKey = GLFW_KEY_V;
            break;
          case Key::R:
            glfwKey = GLFW_KEY_R;
            break;
          case Key::P:
            glfwKey = GLFW_KEY_P;
            break;
          default:
            break;
          }
          m_keyDown[i] = glfwKey != GLFW_KEY_UNKNOWN && glfwGetKey(m_window, glfwKey) == GLFW_PRESS;
        }
        for (int i = 0; i < (int)m_mouseDown.size(); ++i)
          m_mouseDown[i] = glfwGetMouseButton(m_window, i) == GLFW_PRESS;
#elif defined(__ANDROID__)
        // Clear previous frame touch edges before pumping new Android motion/key events.
        BeginAndroidTouchFrame();
        // Block while backgrounded so the native loop does not spin without an active surface.
        PumpAndroidEvents(!m_pAndroidWindow && !WindowShouldClose());
#endif
      }
      float GetFrameTime() const override
      {
        return m_frameTime;
      }
      float GetCpuFrameTimeMs() const override
      {
        return m_cpuFrameTimeMs;
      }
      double GetTime() const override
      {
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - m_started).count();
      }
      int GetScreenWidth() const override
      {
#ifdef _WIN32
        int w = 0, h = 0;
        if (m_window)
          glfwGetWindowSize(m_window, &w, &h);
        return w > 0 ? w : m_windowDesc.width;
#elif defined(__ANDROID__)
        if (m_pAndroidWindow)
        {
          const int iWidth = ANativeWindow_getWidth(m_pAndroidWindow);
          if (iWidth > 0)
            return iWidth;
        }
        return m_extent.width > 0 ? (int)m_extent.width : m_windowDesc.width;
#endif
      }
      int GetScreenHeight() const override
      {
#ifdef _WIN32
        int w = 0, h = 0;
        if (m_window)
          glfwGetWindowSize(m_window, &w, &h);
        return h > 0 ? h : m_windowDesc.height;
#elif defined(__ANDROID__)
        if (m_pAndroidWindow)
        {
          const int iHeight = ANativeWindow_getHeight(m_pAndroidWindow);
          if (iHeight > 0)
            return iHeight;
        }
        return m_extent.height > 0 ? (int)m_extent.height : m_windowDesc.height;
#endif
      }
      SafeAreaInsets GetSafeAreaInsets() const override
      {
#ifdef __ANDROID__
        return m_oAndroidSafeInsets;
#else
        return {};
#endif
      }
      Vec2 GetMousePosition() const override
      {
#ifdef _WIN32
        double x = 0, y = 0;
        if (m_window)
          glfwGetCursorPos(m_window, &x, &y);
        return {(float)x, (float)y};
#elif defined(__ANDROID__)
        return m_v2PointerPosition;
#endif
      }
      bool IsKeyPressed(Key key) const override
      {
        size_t i = (size_t)key;
        return i < m_keyDown.size() && m_keyDown[i] && !m_keyPrevious[i];
      }
      bool IsKeyDown(Key key) const override
      {
        size_t i = (size_t)key;
        return i < m_keyDown.size() && m_keyDown[i];
      }
      bool IsMouseButtonPressed(MouseButton button) const override
      {
        size_t i = (size_t)button;
        return i < m_mouseDown.size() && m_mouseDown[i] && !m_mousePrevious[i];
      }
      bool IsMouseButtonDown(MouseButton button) const override
      {
        size_t i = (size_t)button;
        return i < m_mouseDown.size() && m_mouseDown[i];
      }
      bool IsMouseButtonReleased(MouseButton button) const override
      {
        size_t i = (size_t)button;
        return i < m_mouseDown.size() && !m_mouseDown[i] && m_mousePrevious[i];
      }
      std::size_t GetTouchCount() const override
      {
#ifdef __ANDROID__
        std::size_t uCount = 0;
        for (const TouchPoint &oTouch : m_aoAndroidTouches)
          if (oTouch.active)
            ++uCount;
        return uCount;
#else
        return 0;
#endif
      }
      TouchPoint GetTouch(std::size_t uIndex) const override
      {
#ifdef __ANDROID__
        std::size_t uCurrent = 0;
        for (const TouchPoint &oTouch : m_aoAndroidTouches)
        {
          if (!oTouch.active)
            continue;
          if (uCurrent == uIndex)
            return oTouch;
          ++uCurrent;
        }
#else
        (void)uIndex;
#endif
        return {};
      }
      int GetCharPressed() override
      {
        if (m_charQueue.empty())
          return 0;
        int c = m_charQueue.front();
        m_charQueue.pop_front();
        return c;
      }
      const char *GetClipboardText() const override
      {
#ifdef _WIN32
        const char *text = m_window ? glfwGetClipboardString(m_window) : nullptr;
        return text ? text : "";
#else
        return "";
#endif
      }
      void SetClipboardText(const char *text) override
      {
#ifdef _WIN32
        if (m_window)
          glfwSetClipboardString(m_window, text ? text : "");
#else
        (void)text;
#endif
      }
      void SetTargetFPS(unsigned int fps) override
      {
        m_targetFps = fps;
      }
      void CloseWindow() override
      {
#ifdef _WIN32
        if (m_window)
          glfwSetWindowShouldClose(m_window, GL_TRUE);
#elif defined(__ANDROID__)
        m_bAndroidDestroyRequested = true;
        if (m_pAndroidApp && m_pAndroidApp->activity)
          ANativeActivity_finish(m_pAndroidApp->activity);
#endif
      }
      void *NativeWindow() const override
      {
#ifdef _WIN32
        return m_window;
#elif defined(__ANDROID__)
        return m_pAndroidWindow;
#endif
      }

      void DrawRect(Rect rect, Color color, float radius = 0.0f, float border = 0.0f) override
      {
        if (rect.width <= 0 || rect.height <= 0)
          return;
        if (radius <= 0.01f)
        {
          if (border <= 0.0f)
          {
            AddQuad(m_whiteTexture.id, {rect.x, rect.y}, {rect.x + rect.width, rect.y},
                    {rect.x + rect.width, rect.y + rect.height}, {rect.x, rect.y + rect.height}, color);
            return;
          }
          DrawLine({rect.x, rect.y}, {rect.x + rect.width, rect.y}, border, color);
          DrawLine({rect.x + rect.width, rect.y}, {rect.x + rect.width, rect.y + rect.height}, border, color);
          DrawLine({rect.x + rect.width, rect.y + rect.height}, {rect.x, rect.y + rect.height}, border, color);
          DrawLine({rect.x, rect.y + rect.height}, {rect.x, rect.y}, border, color);
          return;
        }
        radius = std::clamp(radius, 0.0f, std::min(rect.width, rect.height) * 0.5f);
        const std::array<Vec2, 36> outer = RoundedOutline(rect, radius);
        if (border <= 0.0f)
        {
          Vec2 center{rect.x + rect.width * 0.5f, rect.y + rect.height * 0.5f};
          for (size_t i = 0; i < outer.size(); ++i)
            AddTriangle(m_whiteTexture.id, center, outer[i], outer[(i + 1) % outer.size()], color);
          return;
        }
        Rect innerRect{rect.x + border, rect.y + border, rect.width - 2 * border, rect.height - 2 * border};
        if (innerRect.width <= 0 || innerRect.height <= 0)
        {
          Vec2 center{rect.x + rect.width * 0.5f, rect.y + rect.height * 0.5f};
          for (size_t i = 0; i < outer.size(); ++i)
            AddTriangle(m_whiteTexture.id, center, outer[i], outer[(i + 1) % outer.size()], color);
          return;
        }
        const std::array<Vec2, 36> inner = RoundedOutline(innerRect, std::max(0.0f, radius - border));
        for (size_t i = 0; i < outer.size(); ++i)
        {
          size_t j = (i + 1) % outer.size();
          AddTriangle(m_whiteTexture.id, outer[i], outer[j], inner[j], color);
          AddTriangle(m_whiteTexture.id, outer[i], inner[j], inner[i], color);
        }
      }

      void DrawLine(Vec2 from, Vec2 to, float thickness, Color color) override
      {
        const float dx = to.x - from.x, dy = to.y - from.y;
        const float length = std::sqrt(dx * dx + dy * dy);
        if (length <= 0.001f || thickness <= 0.0f)
          return;
        const float nx = -dy * thickness * 0.5f / length;
        const float ny = dx * thickness * 0.5f / length;
        AddQuad(m_whiteTexture.id, {from.x + nx, from.y + ny}, {to.x + nx, to.y + ny}, {to.x - nx, to.y - ny},
                {from.x - nx, from.y - ny}, color);
      }

      void DrawTriangleFilled(Vec2 v2A, Vec2 v2B, Vec2 v2C, Color oColor) override
      {
        AddTriangle(m_whiteTexture.id, v2A, v2B, v2C, oColor);
      }

      void DrawTexture(Texture texture, Rect source, Rect destination, Color tint) override
      {
        DrawTexturePro(texture, source, destination, {}, 0.0f, tint);
      }

      void DrawTexturePro(Texture texture, Rect source, Rect destination, Vec2 origin, float rotation,
                          Color tint) override
      {
        auto it = m_textures.find(texture.id);
        if (it == m_textures.end() || destination.width == 0 || destination.height == 0)
          return;
        const TextureResource &image = it->second;
        float u0 = source.x / image.width, u1 = (source.x + std::abs(source.width)) / image.width;
        float v0 = source.y / image.height, v1 = (source.y + std::abs(source.height)) / image.height;
        if (source.width < 0)
          std::swap(u0, u1);
        if (source.height < 0)
          std::swap(v0, v1);
        Vec2 p[4] = {{-origin.x, -origin.y},
                     {destination.width - origin.x, -origin.y},
                     {destination.width - origin.x, destination.height - origin.y},
                     {-origin.x, destination.height - origin.y}};
        const float c = std::cos(rotation * 0.017453292519943295f), s = std::sin(rotation * 0.017453292519943295f);
        for (Vec2 &q : p)
        {
          const float x = q.x * c - q.y * s, y = q.x * s + q.y * c;
          q = {destination.x + origin.x + x, destination.y + origin.y + y};
        }
        AddQuad(texture.id, p[0], p[1], p[2], p[3], tint, u0, v0, u1, v1);
      }

      void DrawText(const char *text, Vec2 position, float size, Color color) override
      {
        DrawText(text, position, size, size / 10.0f, color);
      }
      void DrawText(const char *text, Vec2 position, float size, float spacing, Color color) override
      {
        if (!text || !*text || size <= 0.0f || !m_fontTexture)
          return;
        const float scale = size / (float)kDefaultFontBaseSize;
        const float invAtlasW = 1.0f / (float)kDefaultFontAtlasWidth;
        const float invAtlasH = 1.0f / (float)kDefaultFontAtlasHeight;
        float x = position.x, y = position.y;
        const unsigned char *p = reinterpret_cast<const unsigned char *>(text);
        while (*p)
        {
          const unsigned int cp = DecodeUtf8Codepoint(p);
          if (cp == '\n')
          {
            x = position.x;
            y += size + kDefaultFontLineSpacing;
            continue;
          }
          const DefaultGlyphRect &glyph = GetDefaultGlyph(cp);
          const float glyphWidth = (float)glyph.width * scale;
          if (cp != ' ' && cp != '\t')
          {
            const float u0 = (float)glyph.x * invAtlasW;
            const float v0 = (float)glyph.y * invAtlasH;
            const float u1 = (float)(glyph.x + glyph.width) * invAtlasW;
            const float v1 = (float)(glyph.y + kDefaultFontBaseSize) * invAtlasH;
            AddQuad(m_fontTexture.id, {x, y}, {x + glyphWidth, y}, {x + glyphWidth, y + size}, {x, y + size},
                    color, u0, v0, u1, v1);
          }
          x += glyphWidth + spacing;
        }
      }
      Vec2 MeasureText(const char *text, float size) const override
      {
        return MeasureText(text, size, size / 10.0f);
      }
      Vec2 MeasureText(const char *text, float size, float spacing) const override
      {
        return MeasureDefaultFontText(text, size, spacing);
      }

      Texture CreateTexture(const ImageData &image) override
      {
        if (image.width <= 0 || image.height <= 0)
          return {};
        const size_t width = (size_t)image.width;
        const size_t height = (size_t)image.height;
        if (width > std::numeric_limits<size_t>::max() / 4 / height)
          return {};
        const size_t pixelBytes = width * height * 4;
        if (image.rgba.size() < pixelBytes)
          return {};
        TextureResource resource{};
        VkBuffer staging = VK_NULL_HANDLE;
        VkDeviceMemory stagingMemory = VK_NULL_HANDLE;
        try
        {
          resource = CreateImageResource(image.width, image.height,
                                         VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, false);
          CreateBuffer((VkDeviceSize)pixelBytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                       VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, staging,
                       stagingMemory);
          void *mapped = nullptr;
          Check(vkMapMemory(m_device, stagingMemory, 0, (VkDeviceSize)pixelBytes, 0, &mapped),
                "vkMapMemory texture staging");
          std::memcpy(mapped, image.rgba.data(), pixelBytes);
          vkUnmapMemory(m_device, stagingMemory);
          VkCommandBuffer command = BeginImmediate();
          TransitionImage(command, resource.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                          VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0,
                          VK_ACCESS_TRANSFER_WRITE_BIT);
          VkBufferImageCopy copy{};
          copy.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
          copy.imageSubresource.layerCount = 1;
          copy.imageExtent = {(uint32_t)image.width, (uint32_t)image.height, 1};
          vkCmdCopyBufferToImage(command, staging, resource.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
          TransitionImage(command, resource.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                          VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT,
                          VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                          VK_ACCESS_SHADER_READ_BIT);
          EndImmediate(command);
          vkDestroyBuffer(m_device, staging, nullptr);
          staging = VK_NULL_HANDLE;
          FreeDeviceMemory(stagingMemory);
          CreateSampler(resource, Filter::Linear);
          CreateDescriptor(resource);
          RegisterBindlessTexture(resource);
          const uint64_t id = ++m_nextTexture;
          m_textures.emplace(id, resource);
          return {id, image.width, image.height, resource.bindlessIndex, 1u};
        }
        catch (const std::exception &e)
        {
          if (staging)
            vkDestroyBuffer(m_device, staging, nullptr);
          FreeDeviceMemory(stagingMemory);
          DestroyTextureResource(resource);
          std::cerr << "[Vulkan] CreateTexture error: " << e.what() << '\n';
          return {};
        }
      }

      static VkFormat ToVulkanTextureFormat(ETextureFormat eFormat) noexcept
      {
        switch (eFormat)
        {
        case ETextureFormat::RGBA8Unorm:
          return VK_FORMAT_R8G8B8A8_UNORM;
        case ETextureFormat::RGBA8Srgb:
          return VK_FORMAT_R8G8B8A8_SRGB;
        case ETextureFormat::D32Float:
          return VK_FORMAT_D32_SFLOAT;
        case ETextureFormat::BC7Unorm:
          return VK_FORMAT_BC7_UNORM_BLOCK;
        case ETextureFormat::BC7Srgb:
          return VK_FORMAT_BC7_SRGB_BLOCK;
        case ETextureFormat::ASTC_4x4_Unorm:
          return VK_FORMAT_ASTC_4x4_UNORM_BLOCK;
        case ETextureFormat::ASTC_4x4_Srgb:
          return VK_FORMAT_ASTC_4x4_SRGB_BLOCK;
        case ETextureFormat::ASTC_6x6_Unorm:
          return VK_FORMAT_ASTC_6x6_UNORM_BLOCK;
        case ETextureFormat::ASTC_6x6_Srgb:
          return VK_FORMAT_ASTC_6x6_SRGB_BLOCK;
        case ETextureFormat::ASTC_8x8_Unorm:
          return VK_FORMAT_ASTC_8x8_UNORM_BLOCK;
        case ETextureFormat::ASTC_8x8_Srgb:
          return VK_FORMAT_ASTC_8x8_SRGB_BLOCK;
        }
        return VK_FORMAT_UNDEFINED;
      }

      bool SupportsTextureFormat(ETextureFormat eFormat) const override
      {
        switch (eFormat)
        {
        case ETextureFormat::RGBA8Unorm:
        case ETextureFormat::RGBA8Srgb:
        case ETextureFormat::D32Float:
          return true;
        case ETextureFormat::BC7Unorm:
        case ETextureFormat::BC7Srgb:
          return m_supportsBC;
        case ETextureFormat::ASTC_4x4_Unorm:
        case ETextureFormat::ASTC_4x4_Srgb:
        case ETextureFormat::ASTC_6x6_Unorm:
        case ETextureFormat::ASTC_6x6_Srgb:
        case ETextureFormat::ASTC_8x8_Unorm:
        case ETextureFormat::ASTC_8x8_Srgb:
          return m_supportsAstcLdr;
        }
        return false;
      }

      Texture CreateTextureWithMips(const TextureUploadDesc &oDesc) override
      {
        const ETextureFormat eFormat = ResolveTextureUploadFormat(oDesc);
        if (eFormat == ETextureFormat::D32Float || !SupportsTextureFormat(eFormat))
          return {};
        const VkFormat vkFormat = ToVulkanTextureFormat(eFormat);
        if (vkFormat == VK_FORMAT_UNDEFINED)
          return {};
        if (oDesc.width <= 0 || oDesc.height <= 0 || oDesc.mipCount == 0 || !oDesc.pMips)
          return {};

        size_t totalBytes = 0;
        std::vector<VkBufferImageCopy> regions;
        std::vector<size_t> mipByteSizes;
        regions.reserve(oDesc.mipCount);
        mipByteSizes.reserve(oDesc.mipCount);

        int expectedW = oDesc.width;
        int expectedH = oDesc.height;
        for (uint32_t mip = 0; mip < oDesc.mipCount; ++mip)
        {
          const TextureMipData &oMip = oDesc.pMips[mip];
          if (oMip.width != expectedW || oMip.height != expectedH || !oMip.pRgba)
            return {};
          const size_t mipBytes =
              CalculateTextureMipByteSize(eFormat, (uint32_t)oMip.width, (uint32_t)oMip.height);
          if (mipBytes == 0 || oMip.uByteSize < mipBytes)
            return {};

          // Align each mip's staging bufferOffset to 16 bytes (satisfies BC7/ASTC 16-byte block alignment).
          const size_t alignedOffset = (totalBytes + 15u) & ~size_t(15u);
          if (alignedOffset < totalBytes || alignedOffset > std::numeric_limits<size_t>::max() - mipBytes)
            return {};

          VkBufferImageCopy copy{};
          copy.bufferOffset = (VkDeviceSize)alignedOffset;
          copy.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
          copy.imageSubresource.mipLevel = mip;
          copy.imageSubresource.baseArrayLayer = 0;
          copy.imageSubresource.layerCount = 1;
          copy.imageExtent = {(uint32_t)oMip.width, (uint32_t)oMip.height, 1};
          regions.push_back(copy);
          mipByteSizes.push_back(mipBytes);

          totalBytes = alignedOffset + mipBytes;
          expectedW = std::max(1, expectedW >> 1);
          expectedH = std::max(1, expectedH >> 1);
        }

        TextureResource resource{};
        VkBuffer staging = VK_NULL_HANDLE;
        VkDeviceMemory stagingMemory = VK_NULL_HANDLE;
        try
        {
          resource = CreateImageResource(oDesc.width, oDesc.height,
                                         VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, false,
                                         oDesc.mipCount, vkFormat);
          CreateBuffer((VkDeviceSize)totalBytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                       VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, staging,
                       stagingMemory);
          void *mapped = nullptr;
          Check(vkMapMemory(m_device, stagingMemory, 0, (VkDeviceSize)totalBytes, 0, &mapped),
                "vkMapMemory mip texture staging");
          auto *pDst = static_cast<uint8_t *>(mapped);
          for (uint32_t mip = 0; mip < oDesc.mipCount; ++mip)
          {
            const TextureMipData &oMip = oDesc.pMips[mip];
            std::memcpy(pDst + regions[mip].bufferOffset, oMip.pRgba, mipByteSizes[mip]);
          }
          vkUnmapMemory(m_device, stagingMemory);

          VkCommandBuffer command = BeginImmediate();
          TransitionImage(command, resource.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                          VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0,
                          VK_ACCESS_TRANSFER_WRITE_BIT, oDesc.mipCount);
          vkCmdCopyBufferToImage(command, staging, resource.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                 (uint32_t)regions.size(), regions.data());
          TransitionImage(command, resource.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                          VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT,
                          VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                          VK_ACCESS_SHADER_READ_BIT, oDesc.mipCount);
          EndImmediate(command);

          vkDestroyBuffer(m_device, staging, nullptr);
          staging = VK_NULL_HANDLE;
          FreeDeviceMemory(stagingMemory);

          CreateSampler(resource, Filter::Linear, oDesc.mipCount, true);
          CreateDescriptor(resource);
          RegisterBindlessTexture(resource);

          const uint64_t id = ++m_nextTexture;
          m_textures.emplace(id, resource);
          return {id, oDesc.width, oDesc.height, resource.bindlessIndex, oDesc.mipCount, eFormat};
        }
        catch (const std::exception &e)
        {
          if (staging)
            vkDestroyBuffer(m_device, staging, nullptr);
          FreeDeviceMemory(stagingMemory);
          DestroyTextureResource(resource);
          std::cerr << "[Vulkan] CreateTextureWithMips error: " << e.what() << '\n';
          return {};
        }
      }

      RenderTexture CreateRenderTexture(int width, int height) override
      {
        if (width <= 0 || height <= 0)
          return {};
        TextureResource resource{};
        try
        {
          resource = CreateImageResource(width, height,
                                         VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, true);
          VkCommandBuffer command = BeginImmediate();
          TransitionImage(command, resource.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                          VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0,
                          VK_ACCESS_SHADER_READ_BIT);
          EndImmediate(command);
          VkImageView view = resource.view;
          VkFramebufferCreateInfo fb{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
          fb.renderPass = m_targetRenderPass;
          fb.attachmentCount = 1;
          fb.pAttachments = &view;
          fb.width = width;
          fb.height = height;
          fb.layers = 1;
          Check(vkCreateFramebuffer(m_device, &fb, nullptr, &resource.framebuffer),
                "vkCreateFramebuffer render texture");
          CreateSampler(resource, Filter::Linear);
          CreateDescriptor(resource);
          RegisterBindlessTexture(resource);
          const uint64_t id = ++m_nextTexture;
          m_textures.emplace(id, resource);
          return {id, {id, width, height, resource.bindlessIndex}};
        }
        catch (const std::exception &e)
        {
          DestroyTextureResource(resource);
          std::cerr << "[Vulkan] CreateRenderTexture error: " << e.what() << '\n';
          return {};
        }
      }

      void DestroyTexture(Texture texture) override
      {
        if (texture.id == m_whiteTexture.id || texture.id == m_fontTexture.id || !m_device)
          return;
        auto it = m_textures.find(texture.id);
        if (it == m_textures.end())
          return;
        try
        {
          FlushIfTexture(texture.id);
          DeferredDelete retired{};
          retired.texture = it->second;
          m_textures.erase(it);
          EnqueueDeferredDelete(std::move(retired));
        }
        catch (const std::exception &e)
        {
          std::cerr << "[Vulkan] DestroyTexture error: " << e.what() << '\n';
        }
      }
      void DestroyRenderTexture(RenderTexture target) override
      {
        DestroyTexture(target.texture);
      }
      // F2-02: offscreen Color+Depth target for the Viewport. Color uses the swapchain format so the 3D
      // pipelines (baked against m_scene3DPass) stay render-pass compatible with m_offscreenPass.
      SRenderTarget CreateRenderTarget(const SRenderTargetDesc &oDesc) override
      {
        if (!m_3dReady || !m_offscreenPass[0] || !m_device)
          return {};
        const int iWidth = std::max(1, oDesc.m_iWidth);
        const int iHeight = std::max(1, oDesc.m_iHeight);
        TextureResource oColor{};
        TextureResource oDepth{};
        try
        {
          oColor = CreateImageResource(iWidth, iHeight,
                                       VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, false, 1,
                                       m_format);
          oDepth = CreateDepthImageResource(iWidth, iHeight);
          VkCommandBuffer command = BeginImmediate();
          TransitionImage(command, oColor.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                          VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0,
                          VK_ACCESS_SHADER_READ_BIT);
          EndImmediate(command);
          VkImageView aViews[2] = {oColor.view, oDepth.view};
          VkFramebufferCreateInfo fb{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
          fb.renderPass = m_offscreenPass[0];
          fb.attachmentCount = 2;
          fb.pAttachments = aViews;
          fb.width = (uint32_t)iWidth;
          fb.height = (uint32_t)iHeight;
          fb.layers = 1;
          Check(vkCreateFramebuffer(m_device, &fb, nullptr, &oColor.framebuffer), "vkCreateFramebuffer viewport");
          CreateSampler(oColor, Filter::Linear);
          RegisterBindlessTexture(oColor);
          const uint64_t uColorId = ++m_nextTexture;
          const uint64_t uDepthId = ++m_nextTexture;
          SRenderTarget oTarget{};
          oTarget.m_oColor = {uColorId, {uColorId, iWidth, iHeight, oColor.bindlessIndex}};
          oTarget.m_oDepth = {uDepthId, iWidth, iHeight, kInvalidBindlessIndex};
          oTarget.m_uId = ++m_nextTexture;
          oTarget.m_iWidth = iWidth;
          oTarget.m_iHeight = iHeight;
          m_textures.emplace(uColorId, oColor);
          m_textures.emplace(uDepthId, oDepth);
          return oTarget;
        }
        catch (const std::exception &e)
        {
          DestroyTextureResource(oColor);
          DestroyTextureResource(oDepth);
          std::cerr << "[Vulkan] CreateRenderTarget error: " << e.what() << '\n';
          return {};
        }
      }
      Texture CreateDepthTexture(const SDepthTextureDesc &oDesc) override
      {
        if (!m_3dReady || !m_depthOnlyPass[0] || !m_device)
          return {};
        const int iWidth = std::max(1, oDesc.m_iWidth);
        const int iHeight = std::max(1, oDesc.m_iHeight);
        TextureResource oDepth{};
        try
        {
          oDepth = CreateDepthImageResource(iWidth, iHeight, oDesc.m_bSampleable);
          VkFramebufferCreateInfo fb{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
          fb.renderPass = m_depthOnlyPass[0];
          fb.attachmentCount = 1;
          fb.pAttachments = &oDepth.view;
          fb.width = (uint32_t)iWidth;
          fb.height = (uint32_t)iHeight;
          fb.layers = 1;
          Check(vkCreateFramebuffer(m_device, &fb, nullptr, &oDepth.framebuffer), "vkCreateFramebuffer depth-only");

          if (oDesc.m_bSampleable)
          {
            const VkImageLayout eInitialSampledLayout =
                (oDesc.m_eSampledLayout == EResourceState::DepthReadOnly)
                    ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL
                    : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            VkCommandBuffer command = BeginImmediate();
            TransitionImage(command, oDepth.image, VK_IMAGE_LAYOUT_UNDEFINED, eInitialSampledLayout,
                            VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0,
                            VK_ACCESS_SHADER_READ_BIT, 1, VK_IMAGE_ASPECT_DEPTH_BIT);
            EndImmediate(command);
            CreateSampler(oDepth, oDesc.m_eFilter, 1, false);
            RegisterBindlessTexture(oDepth, eInitialSampledLayout);
          }

          const uint64_t uDepthId = ++m_nextTexture;
          m_textures.emplace(uDepthId, oDepth);
          return {uDepthId, iWidth, iHeight, oDepth.bindlessIndex, 1u, ETextureFormat::D32Float};
        }
        catch (const std::exception &e)
        {
          DestroyTextureResource(oDepth);
          std::cerr << "[Vulkan] CreateDepthTexture error: " << e.what() << '\n';
          return {};
        }
      }
      bool SupportsSimultaneousDepthReadAndTest() const noexcept override
      {
        return true;
      }
      Texture GetDefaultDepthTexture() const override
      {
        if (!m_3dReady || !m_depth[m_frame].image)
          return {};
        return {m_depth[m_frame].textureId, (int)m_extent.width, (int)m_extent.height,
                m_depth[m_frame].bindlessIndex, 1u, ETextureFormat::D32Float};
      }
      bool CopyDepthTexture(Texture oSrcDepth, Texture oDstDepth) override
      {
        if (!m_3dReady || !m_recording || m_renderTargetRecording || m_scene3DActive || !oDstDepth)
          return false;
        auto itDst = m_textures.find(oDstDepth.id);
        if (itDst == m_textures.end() || !itDst->second.image)
          return false;
        VkImage hSrcImage = VK_NULL_HANDLE;
        uint32_t uSrcW = 0;
        uint32_t uSrcH = 0;
        if (oSrcDepth)
        {
          auto itSrc = m_textures.find(oSrcDepth.id);
          if (itSrc == m_textures.end() || !itSrc->second.image)
            return false;
          hSrcImage = itSrc->second.image;
          uSrcW = static_cast<uint32_t>(itSrc->second.width);
          uSrcH = static_cast<uint32_t>(itSrc->second.height);
        }
        else
        {
          EnsureDepth(m_frame);
          hSrcImage = m_depth[m_frame].image;
          uSrcW = m_extent.width;
          uSrcH = m_extent.height;
        }
        if (!hSrcImage)
          return false;
        if (!m_b2DPassSuspended)
        {
          Flush();
          vkCmdEndRenderPass(m_activeCommand);
          m_b2DPassSuspended = true;
        }
        const uint32_t uCopyW = std::min(uSrcW, static_cast<uint32_t>(itDst->second.width));
        const uint32_t uCopyH = std::min(uSrcH, static_cast<uint32_t>(itDst->second.height));
        if (uCopyW == 0u || uCopyH == 0u)
          return false;
        VkImageCopy oRegion{};
        oRegion.srcSubresource = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 0, 1};
        oRegion.dstSubresource = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 0, 1};
        oRegion.extent = {uCopyW, uCopyH, 1};
        vkCmdCopyImage(m_activeCommand, hSrcImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, itDst->second.image,
                       VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &oRegion);
        ++m_oBarrierStats.m_uDepthCopyCount;
        return true;
      }
      SRhiBarrierStats GetRhiBarrierStats() const noexcept override
      {
        return m_oBarrierStats;
      }
      void ResetRhiBarrierStats() noexcept override
      {
        m_oBarrierStats = {};
      }
      // Deferred: goes through DestroyTexture -> m_deferredDeletes (retired after the frames that may
      // reference it have completed, which covers kMaxFramesInFlight). Color is queued first so its
      // framebuffer is destroyed before the depth view it references.
      void DestroyRenderTarget(const SRenderTarget &oTarget) override
      {
        if (oTarget.m_uId == 0)
          return;
        if (m_scene3DActive)
        {
          std::cerr << "[Vulkan] DestroyRenderTarget called inside a render graph pass\n";
          assert(false && "DestroyRenderTarget called inside a render graph pass");
          return;
        }
        DestroyTexture(oTarget.m_oColor.texture);
        DestroyTexture(oTarget.m_oDepth);
      }
      UiTextureId GetUiTextureId(Texture oTexture) override
      {
        if (!m_bImGuiInitialized || !m_device)
          return kInvalidUiTextureId;
        auto it = m_textures.find(oTexture.id);
        if (it == m_textures.end() || !it->second.sampler || !it->second.view)
          return kInvalidUiTextureId;
        if (!it->second.uiDescriptor)
          it->second.uiDescriptor =
              ImGui_ImplVulkan_AddTexture(it->second.sampler, it->second.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        return (UiTextureId)it->second.uiDescriptor;
      }
      void BeginRenderTexture(RenderTexture target) override
      {
        if (m_recording)
        {
          std::cerr << "[Vulkan] BeginRenderTexture called while a render pass is already active\n";
          assert(!m_recording);
          return;
        }
        auto it = m_textures.find(target.texture.id);
        if (it == m_textures.end() || !it->second.renderTarget)
        {
          std::cerr << "[Vulkan] BeginRenderTexture called with an invalid render texture\n";
          assert(false && "BeginRenderTexture called with an invalid render texture");
          return;
        }
        try
        {
          if (m_renderTargetSubmitted)
          {
            Check(vkWaitForFences(m_device, 1, &m_renderTargetFence, VK_TRUE, UINT64_MAX),
                  "vkWaitForFences render target command");
            m_renderTargetSubmitted = false;
            m_completedRtSerial = m_rtSubmitSerial;
            CollectDeferredDeletes();
          }
          Check(vkResetCommandBuffer(m_renderTargetCommand, 0), "vkResetCommandBuffer render target");
          VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
          begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
          Check(vkBeginCommandBuffer(m_renderTargetCommand, &begin), "vkBeginCommandBuffer render texture");
          m_activeCommand = m_renderTargetCommand;
          m_targetExtent = {(uint32_t)it->second.width, (uint32_t)it->second.height};
          m_targetFlip = false;
          m_activeRenderTarget = target.texture.id;
          m_renderTargetRecording = true;
          m_recording = true;
          m_vertexCount = 0;
          m_bufferOffset = 0;
          m_scissors.clear();
          m_batchTexture = m_whiteTexture.id;
          BeginPass(m_targetRenderPass, it->second.framebuffer, Transparent);
        }
        catch (const std::exception &e)
        {
          std::cerr << "[Vulkan] BeginRenderTexture error: " << e.what() << '\n';
          m_activeCommand = VK_NULL_HANDLE;
          m_recording = false;
          m_renderTargetRecording = false;
          m_targetFlip = false;
          m_activeRenderTarget = 0;
        }
      }
      void EndRenderTexture() override
      {
        if (!m_renderTargetRecording)
        {
          std::cerr << "[Vulkan] EndRenderTexture called without a matching BeginRenderTexture\n";
          assert(m_renderTargetRecording);
          return;
        }
        try
        {
          Flush();
          vkCmdEndRenderPass(m_activeCommand);
          Check(vkEndCommandBuffer(m_activeCommand), "vkEndCommandBuffer render texture");
          VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
          submit.commandBufferCount = 1;
          submit.pCommandBuffers = &m_activeCommand;
          Check(vkResetFences(m_device, 1, &m_renderTargetFence), "vkResetFences render target");
          Check(vkQueueSubmit(m_graphicsQueue, 1, &submit, m_renderTargetFence), "vkQueueSubmit render texture");
          m_renderTargetSubmitted = true;
          ++m_rtSubmitSerial;
        }
        catch (const std::exception &e)
        {
          std::cerr << "[Vulkan] EndRenderTexture error: " << e.what() << '\n';
        }
        m_activeCommand = VK_NULL_HANDLE;
        m_recording = false;
        m_renderTargetRecording = false;
        m_targetFlip = false;
        m_activeRenderTarget = 0;
      }
      void Clear(Color color) override
      {
        if (!m_recording)
          return;
        Flush();
        VkClearAttachment attachment{};
        attachment.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        attachment.colorAttachment = 0;
        attachment.clearValue.color = {color.r / 255.0f, color.g / 255.0f, color.b / 255.0f, color.a / 255.0f};
        VkClearRect rect{};
        rect.rect.extent = m_targetExtent;
        rect.layerCount = 1;
        vkCmdClearAttachments(m_activeCommand, 1, &attachment, 1, &rect);
      }

      void PushScissor(Rect rect) override
      {
        Flush();
        if (!m_scissors.empty())
        {
          Rect parent = m_scissors.back();
          float left = std::max(rect.x, parent.x), top = std::max(rect.y, parent.y);
          float right = std::min(rect.x + rect.width, parent.x + parent.width);
          float bottom = std::min(rect.y + rect.height, parent.y + parent.height);
          rect = {left, top, std::max(0.0f, right - left), std::max(0.0f, bottom - top)};
        }
        m_scissors.push_back(rect);
      }
      void PopScissor() override
      {
        Flush();
        if (!m_scissors.empty())
          m_scissors.pop_back();
      }
      void SetBlendMode(BlendMode mode) override
      {
        const int index = (int)mode;
        if (index < 0 || index >= (int)m_pipelines.size())
        {
          std::cerr << "[Vulkan] SetBlendMode received an unsupported blend mode\n";
          return;
        }
        Flush();
        m_blendMode = mode;
      }
      void SetTextureFilter(Texture texture, Filter filter) override
      {
        auto it = m_textures.find(texture.id);
        if (it == m_textures.end())
          return;
        try
        {
          FlushIfTexture(texture.id);
          TextureResource updated{};
          updated.view = it->second.view;
          try
          {
            CreateSampler(updated, filter);
            CreateDescriptor(updated);
          }
          catch (...)
          {
            if (updated.descriptor && updated.descriptorPool)
              vkFreeDescriptorSets(m_device, updated.descriptorPool, 1, &updated.descriptor);
            if (updated.sampler)
              vkDestroySampler(m_device, updated.sampler, nullptr);
            throw;
          }
          DeferredDelete retired{};
          retired.texture.sampler = it->second.sampler;
          retired.texture.descriptor = it->second.descriptor;
          retired.texture.descriptorPool = it->second.descriptorPool;
          it->second.sampler = updated.sampler;
          it->second.descriptor = updated.descriptor;
          it->second.descriptorPool = updated.descriptorPool;
          if (m_bindlessReady && it->second.bindlessIndex != kInvalidBindlessIndex)
            WriteBindlessTexture(it->second.bindlessIndex, it->second.view, it->second.sampler);
          EnqueueDeferredDelete(std::move(retired));
        }
        catch (const std::exception &e)
        {
          std::cerr << "[Vulkan] SetTextureFilter error: " << e.what() << '\n';
        }
      }

      Shader LoadShader(const std::string &vertexSpirv, const std::string &fragmentSpirv) override
      {
        ShaderResource shader{};
        shader.vertexPath = vertexSpirv;
        shader.fragmentPath = fragmentSpirv;
        try
        {
          // Only validate the SPIR-V here. The 2D batcher pipelines are built lazily in UseShader so a shader
          // that is only meant for the 3D RHI (different vertex/descriptor layout) never needs them.
          // fragmentSpirv may be empty for depth-only 3D shadow pipelines (hasColorAttachment == false).
          VkShaderModule vs = CreateShaderModule(vertexSpirv);
          VkShaderModule fs = VK_NULL_HANDLE;
          if (!fragmentSpirv.empty())
          {
            try
            {
              fs = CreateShaderModule(fragmentSpirv);
            }
            catch (...)
            {
              vkDestroyShaderModule(m_device, vs, nullptr);
              throw;
            }
          }
          vkDestroyShaderModule(m_device, vs, nullptr);
          if (fs)
            vkDestroyShaderModule(m_device, fs, nullptr);
          uint64_t id = ++m_nextShader;
          m_shaders.emplace(id, std::move(shader));
          return {id};
        }
        catch (const std::exception &e)
        {
          DestroyShaderResource(shader);
          std::cerr << "Shader load: " << e.what() << '\n';
          return {};
        }
      }
      void UseShader(Shader shader) override
      {
        Flush();
        m_activeShader = m_shaders.count(shader.id) ? shader.id : 0;
        if (m_activeShader && !EnsureShaderPipelines(m_shaders[m_activeShader]))
          m_activeShader = 0;
      }
      void SetUniform(Shader shader, const char *name, float value) override
      {
        SetUniform(shader, name, &value, 1);
      }
      void SetUniform(Shader shader, const char *name, const float *values, uint32_t count) override
      {
        auto it = m_shaders.find(shader.id);
        if (it == m_shaders.end() || !values || !count)
          return;
        Flush();
        size_t slot = UniformSlot(name);
        for (uint32_t i = 0; i < count && i < it->second.uniforms.size(); ++i)
          it->second.uniforms[(slot + i) % it->second.uniforms.size()] = values[i];
      }
      void DestroyShader(Shader shader) override
      {
        auto it = m_shaders.find(shader.id);
        if (it == m_shaders.end())
          return;
        try
        {
          if (m_activeShader == shader.id)
          {
            Flush();
            m_activeShader = 0;
          }
          DeferredDelete retired{};
          retired.shader = std::move(it->second);
          m_shaders.erase(it);
          EnqueueDeferredDelete(std::move(retired));
        }
        catch (const std::exception &e)
        {
          std::cerr << "[Vulkan] DestroyShader error: " << e.what() << '\n';
        }
      }

      // ---- 3D RHI (F0-03) -------------------------------------------------------------------------
      Buffer CreateBuffer(const BufferDesc &desc) override
      {
        if (!m_3dReady || desc.size == 0)
          return {};
        BufferResource resource{};
        try
        {
          resource.usage = desc.usage;
          resource.ring = desc.ring;
          if (desc.ring)
          {
            if (!resource.allocator.Initialize(desc.size, kFrames))
              return {};
            resource.allocator.BeginFrame(m_frame);
            resource.size = resource.allocator.TotalSize();
          }
          else
            resource.size = desc.size;
          VkBufferUsageFlags usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
          if (desc.usage == BufferUsage::Index)
            usage = VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
          else if (desc.usage == BufferUsage::Storage)
            usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
          CreateBuffer(resource.size, usage, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                       resource.buffer, resource.memory);
          if (desc.ring || desc.initialData)
          {
            Check(vkMapMemory(m_device, resource.memory, 0, resource.size, 0, &resource.mapped),
                  "vkMapMemory 3D buffer");
            if (!desc.ring && desc.initialData)
            {
              std::memcpy(resource.mapped, desc.initialData, desc.size);
              // Static buffers do not keep a persistent mapping; coherent memory needs no flush.
              vkUnmapMemory(m_device, resource.memory);
              resource.mapped = nullptr;
            }
          }
          const uint64_t id = ++m_nextBuffer;
          Buffer handle{};
          handle.id = id;
          handle.size = resource.size;
          handle.usage = desc.usage;
          handle.ring = desc.ring;
          m_buffers.emplace(id, std::move(resource));
          return handle;
        }
        catch (const std::exception &e)
        {
          DestroyBufferResource(resource);
          std::cerr << "[Vulkan] CreateBuffer error: " << e.what() << '\n';
          return {};
        }
      }
      void DestroyBuffer(Buffer buffer) override
      {
        auto it = m_buffers.find(buffer.id);
        if (it == m_buffers.end())
          return;
        DeferredDelete retired{};
        retired.buffer = std::move(it->second);
        m_buffers.erase(it);
        // Any storage binding that still references the buffer falls back to the dummy buffer at draw time.
        EnqueueDeferredDelete(std::move(retired));
      }
      RingAllocation RingAllocate(Buffer buffer, std::uint32_t uSize, std::uint32_t uAlignment) override
      {
        // The current frame region is only safe to write after BeginFrame waited for this slot's fence.
        if (!m_recording || m_renderTargetRecording)
          return {};
        auto it = m_buffers.find(buffer.id);
        if (it == m_buffers.end() || !it->second.ring)
          return {};
        const std::uint32_t uOffset = it->second.allocator.Allocate(uSize, uAlignment);
        if (uOffset == CRingAllocator::kInvalidOffset)
          return {};
        RingAllocation allocation{};
        allocation.buffer = buffer;
        allocation.offset = uOffset;
        allocation.size = uSize;
        allocation.pData = static_cast<char *>(it->second.mapped) + uOffset;
        return allocation;
      }
      Pipeline3D CreatePipeline3D(const PipelineDesc3D &desc) override
      {
        if (!m_3dReady || (desc.vertexStride == 0 && desc.attributeCount != 0) ||
            desc.attributeCount > kMaxVertexAttributes)
          return {};
        auto si = m_shaders.find(desc.shader.id);
        if (si == m_shaders.end())
          return {};
        Pipeline3DResource resource{};
        resource.desc = desc;
        resource.vertexPath = si->second.vertexPath;
        resource.fragmentPath = si->second.fragmentPath;
        try
        {
          resource.pipeline = CreatePipeline3DObject(resource);
          const uint64_t id = ++m_nextPipeline3D;
          m_pipelines3D.emplace(id, std::move(resource));
          return {id};
        }
        catch (const std::exception &e)
        {
          std::cerr << "[Vulkan] CreatePipeline3D error: " << e.what() << '\n';
          return {};
        }
      }
      void DestroyPipeline3D(Pipeline3D pipeline) override
      {
        auto it = m_pipelines3D.find(pipeline.id);
        if (it == m_pipelines3D.end())
          return;
        DeferredDelete retired{};
        retired.pipeline3d = it->second.pipeline;
        m_pipelines3D.erase(it);
        if (m_boundPipeline3D == pipeline.id)
          m_boundPipeline3D = 0;
        EnqueueDeferredDelete(std::move(retired));
      }
      bool BeginScene3D(Color clear) override
      {
        if (!m_3dReady || !m_recording || m_renderTargetRecording || m_scene3DActive)
          return false;
        try
        {
          Flush();
          // Create everything that can fail before the 2D render pass is ended.
          EnsureDepth(m_frame);
          VkFramebuffer framebuffer = GetSceneFramebuffer(m_imageIndex, m_frame);
          // alpha == 0 keeps the 2D content already drawn this frame; otherwise the color is cleared.
          const bool bClear = clear.a != 0;
          vkCmdEndRenderPass(m_activeCommand);
          VkClearValue aClears[2]{};
          aClears[0].color = {clear.r / 255.0f, clear.g / 255.0f, clear.b / 255.0f, clear.a / 255.0f};
          aClears[1].depthStencil = {kReverseZClearDepth, 0};
          VkRenderPassBeginInfo info{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
          info.renderPass = m_scene3DPass[bClear ? 1 : 0];
          info.framebuffer = framebuffer;
          info.renderArea.extent = m_extent;
          info.clearValueCount = 2;
          info.pClearValues = aClears;
          vkCmdBeginRenderPass(m_activeCommand, &info, VK_SUBPASS_CONTENTS_INLINE);
          // Negative height flips Y so shaders and projections stay GL style (+Y up) and CCW stays front-facing.
          VkViewport viewport{0.0f, (float)m_extent.height, (float)m_extent.width, -(float)m_extent.height, 0.0f, 1.0f};
          vkCmdSetViewport(m_activeCommand, 0, 1, &viewport);
          VkRect2D scissor{{0, 0}, m_extent};
          vkCmdSetScissor(m_activeCommand, 0, 1, &scissor);
          m_scene3DActive = true;
          m_boundPipeline3D = 0;
          m_storageSet = VK_NULL_HANDLE;
          m_storageDirty = true;
          for (BufferRange &range : m_storageRanges)
            range = {};
          if (m_bindlessReady && m_bindlessSet)
            vkCmdBindDescriptorSets(m_activeCommand, VK_PIPELINE_BIND_POINT_GRAPHICS, m_layout3D, 1, 1,
                                    &m_bindlessSet, 0, nullptr);
          return true;
        }
        catch (const std::exception &e)
        {
          std::cerr << "[Vulkan] BeginScene3D error: " << e.what() << '\n';
          return false;
        }
      }
      void EndScene3D() override
      {
        if (!m_scene3DActive)
          return;
        vkCmdEndRenderPass(m_activeCommand);
        m_scene3DActive = false;
        m_boundPipeline3D = 0;
        // Resume the 2D pass on the same framebuffer, preserving what was drawn so far.
        BeginPass(m_resumePass, m_framebuffers[m_imageIndex], Transparent);
        m_b2DPassSuspended = false;
      }
      void EmitRenderGraphBarriers(const RGBarrierDesc *pBarriers, std::uint32_t uCount) override
      {
        if (!m_recording || m_renderTargetRecording || m_scene3DActive || !pBarriers || uCount == 0)
          return;
        auto fnMapState = [](EResourceState eState, VkImageLayout &eLayout, VkPipelineStageFlags &uStage,
                             VkAccessFlags &uAccess) {
          switch (eState)
          {
          case EResourceState::ColorAttachment:
            eLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            uStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
            uAccess = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
            break;
          case EResourceState::DepthAttachment:
            eLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
            uStage = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
            uAccess = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
            break;
          case EResourceState::DepthReadOnly:
            eLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
            uStage = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT |
                     VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
            uAccess = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_SHADER_READ_BIT;
            break;
          case EResourceState::ShaderRead:
            eLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            uStage = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
            uAccess = VK_ACCESS_SHADER_READ_BIT;
            break;
          case EResourceState::TransferSrc:
            eLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
            uStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
            uAccess = VK_ACCESS_TRANSFER_READ_BIT;
            break;
          case EResourceState::TransferDst:
            eLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            uStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
            uAccess = VK_ACCESS_TRANSFER_WRITE_BIT;
            break;
          case EResourceState::Present:
            eLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
            uStage = VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT;
            uAccess = 0;
            break;
          case EResourceState::Undefined:
          default:
            eLayout = VK_IMAGE_LAYOUT_UNDEFINED;
            uStage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
            uAccess = 0;
            break;
          }
        };

        std::vector<VkImageMemoryBarrier> vctVkBarriers;
        vctVkBarriers.reserve(uCount);
        VkPipelineStageFlags uSrcStageMask = 0;
        VkPipelineStageFlags uDstStageMask = 0;

        for (std::uint32_t uIdx = 0; uIdx < uCount; ++uIdx)
        {
          const RGBarrierDesc &oDesc = pBarriers[uIdx];
          // Backbuffer transitions (PRESENT_SRC_KHR <-> COLOR_ATTACHMENT_OPTIMAL) are performed by VkRenderPass.
          if (oDesc.m_bIsBackbuffer)
            continue;
          VkImage hImage = VK_NULL_HANDLE;
          VkImageAspectFlags uAspect = oDesc.m_bIsDepth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
          if (oDesc.m_oTexture)
          {
            auto it = m_textures.find(oDesc.m_oTexture.id);
            if (it == m_textures.end() || !it->second.image)
              continue;
            hImage = it->second.image;
          }
          else if (oDesc.m_bIsDepth)
          {
            // Default depth buffer initial transition from UNDEFINED is handled by m_scene3DPass.
            if (oDesc.m_eBefore == EResourceState::Undefined && oDesc.m_eAfter == EResourceState::DepthAttachment)
              continue;
            EnsureDepth(m_frame);
            hImage = m_depth[m_frame].image;
          }
          if (!hImage)
            continue;

          VkImageLayout eOldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
          VkImageLayout eNewLayout = VK_IMAGE_LAYOUT_UNDEFINED;
          VkPipelineStageFlags uSrcStage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
          VkPipelineStageFlags uDstStage = VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT;
          VkAccessFlags uSrcAccess = 0;
          VkAccessFlags uDstAccess = 0;
          fnMapState(oDesc.m_eBefore, eOldLayout, uSrcStage, uSrcAccess);
          fnMapState(oDesc.m_eAfter, eNewLayout, uDstStage, uDstAccess);

          VkImageMemoryBarrier oBarrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
          oBarrier.oldLayout = eOldLayout;
          oBarrier.newLayout = eNewLayout;
          oBarrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
          oBarrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
          oBarrier.image = hImage;
          oBarrier.subresourceRange.aspectMask = uAspect;
          oBarrier.subresourceRange.baseMipLevel = 0;
          oBarrier.subresourceRange.levelCount = 1;
          oBarrier.subresourceRange.baseArrayLayer = 0;
          oBarrier.subresourceRange.layerCount = 1;
          oBarrier.srcAccessMask = uSrcAccess;
          oBarrier.dstAccessMask = uDstAccess;
          vctVkBarriers.push_back(oBarrier);
          uSrcStageMask |= uSrcStage;
          uDstStageMask |= uDstStage;

          ++m_oBarrierStats.m_uTotalBarriersEmitted;
          if (IsDepthAttachmentToShaderReadBarrier(oDesc))
            ++m_oBarrierStats.m_uDepthAttachmentToShaderReadCount;
          if (IsToDepthAttachmentBarrier(oDesc))
            ++m_oBarrierStats.m_uToDepthAttachmentCount;
          if (IsToDepthReadOnlyBarrier(oDesc))
            ++m_oBarrierStats.m_uToDepthReadOnlyCount;
        }

        if (vctVkBarriers.empty())
          return;

        if (!m_b2DPassSuspended)
        {
          Flush();
          vkCmdEndRenderPass(m_activeCommand);
          m_b2DPassSuspended = true;
        }
        vkCmdPipelineBarrier(m_activeCommand, uSrcStageMask ? uSrcStageMask : VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                             uDstStageMask ? uDstStageMask : VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0, nullptr, 0,
                             nullptr, static_cast<uint32_t>(vctVkBarriers.size()), vctVkBarriers.data());
      }
      bool BeginRenderGraphPass(const RGRenderPassDesc &oDesc) override
      {
        if (!m_3dReady || !m_recording || m_renderTargetRecording || m_scene3DActive)
          return false;
        try
        {
          if (!m_b2DPassSuspended)
          {
            Flush();
            vkCmdEndRenderPass(m_activeCommand);
            m_b2DPassSuspended = true;
          }

          if (oDesc.m_bHasColor && oDesc.m_bUseBackbuffer && oDesc.m_bHasDepth)
          {
            EnsureDepth(m_frame);
            VkFramebuffer framebuffer = GetSceneFramebuffer(m_imageIndex, m_frame);
            const bool bClearColor = (oDesc.m_eColorLoadOp == ELoadOp::Clear);
            VkClearValue aClears[2]{};
            aClears[0].color = {oDesc.m_oClearColor.r / 255.0f, oDesc.m_oClearColor.g / 255.0f,
                                oDesc.m_oClearColor.b / 255.0f, oDesc.m_oClearColor.a / 255.0f};
            aClears[1].depthStencil = {oDesc.m_fClearDepth, 0};
            VkRenderPassBeginInfo info{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
            info.renderPass = oDesc.m_bDepthReadOnly ? m_scene3DReadOnlyDepthPass[bClearColor ? 1 : 0]
                                                     : m_scene3DPass[bClearColor ? 1 : 0];
            info.framebuffer = framebuffer;
            info.renderArea.extent = m_extent;
            info.clearValueCount = 2;
            info.pClearValues = aClears;
            vkCmdBeginRenderPass(m_activeCommand, &info, VK_SUBPASS_CONTENTS_INLINE);
            VkViewport viewport{0.0f, (float)m_extent.height, (float)m_extent.width, -(float)m_extent.height, 0.0f,
                                1.0f};
            vkCmdSetViewport(m_activeCommand, 0, 1, &viewport);
            VkRect2D scissor{{0, 0}, m_extent};
            vkCmdSetScissor(m_activeCommand, 0, 1, &scissor);
          }
          else if (oDesc.m_bHasColor && oDesc.m_bUseBackbuffer && !oDesc.m_bHasDepth)
          {
            // Color-only pass over the swapchain backbuffer (e.g. final Dear ImGui pass with ELoadOp::Load).
            const bool bClearColor = (oDesc.m_eColorLoadOp == ELoadOp::Clear);
            VkClearValue oClear{};
            oClear.color = {oDesc.m_oClearColor.r / 255.0f, oDesc.m_oClearColor.g / 255.0f,
                            oDesc.m_oClearColor.b / 255.0f, oDesc.m_oClearColor.a / 255.0f};
            VkRenderPassBeginInfo info{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
            info.renderPass = bClearColor ? m_screenRenderPass : m_resumePass;
            info.framebuffer = m_framebuffers[m_imageIndex];
            info.renderArea.extent = m_extent;
            info.clearValueCount = bClearColor ? 1u : 0u;
            info.pClearValues = bClearColor ? &oClear : nullptr;
            vkCmdBeginRenderPass(m_activeCommand, &info, VK_SUBPASS_CONTENTS_INLINE);
            VkViewport viewport{0.0f, 0.0f, (float)m_extent.width, (float)m_extent.height, 0.0f, 1.0f};
            vkCmdSetViewport(m_activeCommand, 0, 1, &viewport);
            VkRect2D scissor{{0, 0}, m_extent};
            vkCmdSetScissor(m_activeCommand, 0, 1, &scissor);
          }
          else if (oDesc.m_bHasColor && !oDesc.m_bUseBackbuffer && oDesc.m_bHasDepth && oDesc.m_oColorTarget &&
                   oDesc.m_oDepthTarget)
          {
            // Offscreen Color+Depth target (F2-02). Layout transitions come from the graph barriers.
            auto itColor = m_textures.find(oDesc.m_oColorTarget.texture.id);
            auto itDepth = m_textures.find(oDesc.m_oDepthTarget.id);
            if (itColor == m_textures.end() || itDepth == m_textures.end() || !itColor->second.framebuffer)
              return false;
            const bool bClearColor = (oDesc.m_eColorLoadOp == ELoadOp::Clear);
            VkExtent2D oExtent{(uint32_t)itColor->second.width, (uint32_t)itColor->second.height};
            VkClearValue aClears[2]{};
            aClears[0].color = {oDesc.m_oClearColor.r / 255.0f, oDesc.m_oClearColor.g / 255.0f,
                                oDesc.m_oClearColor.b / 255.0f, oDesc.m_oClearColor.a / 255.0f};
            aClears[1].depthStencil = {oDesc.m_fClearDepth, 0};
            VkRenderPassBeginInfo info{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
            info.renderPass = oDesc.m_bDepthReadOnly ? m_offscreenReadOnlyDepthPass[bClearColor ? 1 : 0]
                                                     : m_offscreenPass[bClearColor ? 1 : 0];
            info.framebuffer = itColor->second.framebuffer;
            info.renderArea.extent = oExtent;
            info.clearValueCount = 2;
            info.pClearValues = aClears;
            vkCmdBeginRenderPass(m_activeCommand, &info, VK_SUBPASS_CONTENTS_INLINE);
            VkViewport viewport{0.0f, (float)oExtent.height, (float)oExtent.width, -(float)oExtent.height, 0.0f, 1.0f};
            vkCmdSetViewport(m_activeCommand, 0, 1, &viewport);
            VkRect2D scissor{{0, 0}, oExtent};
            vkCmdSetScissor(m_activeCommand, 0, 1, &scissor);
          }
          else if (oDesc.m_bHasColor && !oDesc.m_bUseBackbuffer && oDesc.m_oColorTarget)
          {
            auto it = m_textures.find(oDesc.m_oColorTarget.texture.id);
            if (it == m_textures.end() || !it->second.framebuffer)
              return false;
            VkExtent2D oExtent{(uint32_t)it->second.width, (uint32_t)it->second.height};
            VkClearValue oClear{};
            oClear.color = {oDesc.m_oClearColor.r / 255.0f, oDesc.m_oClearColor.g / 255.0f,
                            oDesc.m_oClearColor.b / 255.0f, oDesc.m_oClearColor.a / 255.0f};
            VkRenderPassBeginInfo info{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
            info.renderPass = m_targetRenderPass;
            info.framebuffer = it->second.framebuffer;
            info.renderArea.extent = oExtent;
            info.clearValueCount = 1;
            info.pClearValues = &oClear;
            vkCmdBeginRenderPass(m_activeCommand, &info, VK_SUBPASS_CONTENTS_INLINE);
            VkViewport viewport{0.0f, (float)oExtent.height, (float)oExtent.width, -(float)oExtent.height, 0.0f, 1.0f};
            vkCmdSetViewport(m_activeCommand, 0, 1, &viewport);
            VkRect2D scissor{{0, 0}, oExtent};
            vkCmdSetScissor(m_activeCommand, 0, 1, &scissor);
          }
          else if (!oDesc.m_bHasColor && oDesc.m_bHasDepth && oDesc.m_oDepthTarget)
          {
            // Depth-only pass (F3-03a directional shadow map). Layout transitions come from RenderGraph barriers.
            auto itDepth = m_textures.find(oDesc.m_oDepthTarget.id);
            if (itDepth == m_textures.end() || !itDepth->second.framebuffer || !m_depthOnlyPass[0])
              return false;
            const bool bClearDepth = (oDesc.m_eDepthLoadOp == ELoadOp::Clear);
            VkExtent2D oExtent{(uint32_t)itDepth->second.width, (uint32_t)itDepth->second.height};
            VkClearValue oClear{};
            oClear.depthStencil = {oDesc.m_fClearDepth, 0};
            VkRenderPassBeginInfo info{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
            info.renderPass = m_depthOnlyPass[bClearDepth ? 1 : 0];
            info.framebuffer = itDepth->second.framebuffer;
            info.renderArea.extent = oExtent;
            info.clearValueCount = bClearDepth ? 1u : 0u;
            info.pClearValues = bClearDepth ? &oClear : nullptr;
            vkCmdBeginRenderPass(m_activeCommand, &info, VK_SUBPASS_CONTENTS_INLINE);
            // Negative viewport height keeps CCW winding and shadow UV orientation identical to Metal.
            VkViewport viewport{0.0f, (float)oExtent.height, (float)oExtent.width, -(float)oExtent.height, 0.0f, 1.0f};
            vkCmdSetViewport(m_activeCommand, 0, 1, &viewport);
            VkRect2D scissor{{0, 0}, oExtent};
            vkCmdSetScissor(m_activeCommand, 0, 1, &scissor);
            ++m_oBarrierStats.m_uDepthOnlyPassesBegun;
          }
          else
          {
            return false;
          }

          m_scene3DActive = true;
          m_boundPipeline3D = 0;
          m_storageSet = VK_NULL_HANDLE;
          m_storageDirty = true;
          for (BufferRange &range : m_storageRanges)
            range = {};
          if (oDesc.m_bHasColor && oDesc.m_bHasDepth && m_bindlessReady && m_bindlessSet)
            vkCmdBindDescriptorSets(m_activeCommand, VK_PIPELINE_BIND_POINT_GRAPHICS, m_layout3D, 1, 1, &m_bindlessSet,
                                    0, nullptr);
          return true;
        }
        catch (const std::exception &e)
        {
          std::cerr << "[Vulkan] BeginRenderGraphPass error: " << e.what() << '\n';
          return false;
        }
      }
      void EndRenderGraphPass() override
      {
        EndScene3D();
      }
      bool InitializeImGuiBackend() override
      {
        if (!m_ready || !m_device || !m_resumePass || ImGui::GetCurrentContext() == nullptr)
          return false;
        if (m_bImGuiInitialized)
          ShutdownImGuiBackend();

        const VkDescriptorPoolSize aPoolSizes[] = {
            {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 64},
            {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 64},
            {VK_DESCRIPTOR_TYPE_SAMPLER, 16},
        };
        VkDescriptorPoolCreateInfo oPoolInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        oPoolInfo.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
        oPoolInfo.maxSets = 128;
        oPoolInfo.poolSizeCount = static_cast<uint32_t>(std::size(aPoolSizes));
        oPoolInfo.pPoolSizes = aPoolSizes;
        if (vkCreateDescriptorPool(m_device, &oPoolInfo, nullptr, &m_imguiDescriptorPool) != VK_SUCCESS)
        {
          m_imguiDescriptorPool = VK_NULL_HANDLE;
          return false;
        }

#ifdef _WIN32
        if (m_window)
        {
          if (!ImGui_ImplGlfw_InitForVulkan(m_window, true))
          {
            vkDestroyDescriptorPool(m_device, m_imguiDescriptorPool, nullptr);
            m_imguiDescriptorPool = VK_NULL_HANDLE;
            return false;
          }
          m_bImGuiGlfwInitialized = true;
        }
#endif

        const uint32_t uImageCount = std::max<uint32_t>(2u, static_cast<uint32_t>(m_images.size()));
        ImGui_ImplVulkan_InitInfo oInitInfo{};
        oInitInfo.ApiVersion = m_instanceApiVersion;
        oInitInfo.Instance = m_instance;
        oInitInfo.PhysicalDevice = m_physical;
        oInitInfo.Device = m_device;
        oInitInfo.QueueFamily = m_families.graphics;
        oInitInfo.Queue = m_graphicsQueue;
        oInitInfo.DescriptorPool = m_imguiDescriptorPool;
        oInitInfo.MinImageCount = uImageCount;
        oInitInfo.ImageCount = uImageCount;
        oInitInfo.PipelineInfoMain.RenderPass = m_resumePass;
        oInitInfo.PipelineInfoMain.Subpass = 0;
        oInitInfo.PipelineInfoMain.MSAASamples = VK_SAMPLE_COUNT_1_BIT;

        if (!ImGui_ImplVulkan_Init(&oInitInfo))
        {
#ifdef _WIN32
          if (m_bImGuiGlfwInitialized)
          {
            ImGui_ImplGlfw_Shutdown();
            m_bImGuiGlfwInitialized = false;
          }
#endif
          vkDestroyDescriptorPool(m_device, m_imguiDescriptorPool, nullptr);
          m_imguiDescriptorPool = VK_NULL_HANDLE;
          return false;
        }

        m_bImGuiInitialized = true;
        return true;
      }
      void ShutdownImGuiBackend() override
      {
        if (!m_bImGuiInitialized)
          return;
        WaitIdle();
        // Descriptor sets from ImGui_ImplVulkan_AddTexture die with the ImGui pool; just forget them.
        for (auto &oPair : m_textures)
          oPair.second.uiDescriptor = VK_NULL_HANDLE;
        for (DeferredDelete &oEntry : m_deferredDeletes)
          oEntry.texture.uiDescriptor = VK_NULL_HANDLE;
        ImGui_ImplVulkan_Shutdown();
#ifdef _WIN32
        if (m_bImGuiGlfwInitialized)
        {
          ImGui_ImplGlfw_Shutdown();
          m_bImGuiGlfwInitialized = false;
        }
#endif
        if (m_device && m_imguiDescriptorPool)
        {
          vkDestroyDescriptorPool(m_device, m_imguiDescriptorPool, nullptr);
          m_imguiDescriptorPool = VK_NULL_HANDLE;
        }
        m_bImGuiInitialized = false;
      }
      void BeginImGuiBackendFrame() override
      {
        if (!m_bImGuiInitialized)
          return;
        ImGui_ImplVulkan_NewFrame();
#ifdef _WIN32
        if (m_bImGuiGlfwInitialized)
          ImGui_ImplGlfw_NewFrame();
#endif
      }
      void RenderImGuiDrawData(void *pDrawData) override
      {
        if (!m_bImGuiInitialized || !m_recording || !m_scene3DActive || !m_activeCommand || !pDrawData)
          return;
        ImGui_ImplVulkan_RenderDrawData(static_cast<ImDrawData *>(pDrawData), m_activeCommand);
      }
      void BindPipeline3D(Pipeline3D pipeline) override
      {
        if (!m_scene3DActive)
          return;
        auto it = m_pipelines3D.find(pipeline.id);
        if (it == m_pipelines3D.end())
          return;
        vkCmdBindPipeline(m_activeCommand, VK_PIPELINE_BIND_POINT_GRAPHICS, it->second.pipeline);
        m_boundPipeline3D = pipeline.id;
      }
      void BindStorageBuffer(std::uint32_t uSlot, const BufferRange &range) override
      {
        if (!m_scene3DActive || uSlot >= kMaxStorageSlots)
          return;
        m_storageRanges[uSlot] = range;
        m_storageDirty = true;
      }
      void SetPushConstants(const void *pData, std::uint32_t uSize) override
      {
        if (!m_scene3DActive || !pData || uSize == 0 || uSize > kMaxPushConstantBytes || (uSize & 3u) != 0)
          return;
        vkCmdPushConstants(m_activeCommand, m_layout3D, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                           uSize, pData);
      }
      void Draw(const DrawDesc &desc) override
      {
        if (!m_scene3DActive || !m_boundPipeline3D || desc.vertexCount == 0 || desc.instanceCount == 0)
          return;
        if (desc.vertices.buffer.id == 0)
        {
          if (!PrepareStorageSet())
            return;
          vkCmdDraw(m_activeCommand, desc.vertexCount, desc.instanceCount, desc.firstVertex, 0);
          return;
        }
        auto vi = m_buffers.find(desc.vertices.buffer.id);
        if (vi == m_buffers.end() || vi->second.usage != BufferUsage::Vertex ||
            desc.vertices.offset >= vi->second.size)
          return;
        if (!PrepareStorageSet())
          return;
        VkDeviceSize vertexOffset = desc.vertices.offset;
        vkCmdBindVertexBuffers(m_activeCommand, 0, 1, &vi->second.buffer, &vertexOffset);
        vkCmdDraw(m_activeCommand, desc.vertexCount, desc.instanceCount, desc.firstVertex, 0);
      }
      void DrawIndexed(const DrawIndexedDesc &desc) override
      {
        if (!m_scene3DActive || !m_boundPipeline3D || desc.indexCount == 0 || desc.instanceCount == 0)
          return;
        auto vi = m_buffers.find(desc.vertices.buffer.id);
        auto ii = m_buffers.find(desc.indices.buffer.id);
        if (vi == m_buffers.end() || ii == m_buffers.end() || vi->second.usage != BufferUsage::Vertex ||
            ii->second.usage != BufferUsage::Index || desc.vertices.offset >= vi->second.size ||
            desc.indices.offset >= ii->second.size)
          return;
        const uint32_t uIndexBytes = desc.indexType == IndexType::U16 ? 2u : 4u;
        if ((uint64_t)desc.indices.offset + (uint64_t)desc.indexCount * uIndexBytes > ii->second.size)
        {
          std::cerr << "[Vulkan] DrawIndexed index range exceeds the index buffer\n";
          return;
        }
        if (!PrepareStorageSet())
          return;
        VkDeviceSize vertexOffset = desc.vertices.offset;
        vkCmdBindVertexBuffers(m_activeCommand, 0, 1, &vi->second.buffer, &vertexOffset);
        vkCmdBindIndexBuffer(m_activeCommand, ii->second.buffer, desc.indices.offset,
                             desc.indexType == IndexType::U16 ? VK_INDEX_TYPE_UINT16 : VK_INDEX_TYPE_UINT32);
        vkCmdDrawIndexed(m_activeCommand, desc.indexCount, desc.instanceCount, 0, desc.baseVertex, 0);
      }
      bool SupportsBindless() const override
      {
        return m_bindlessReady;
      }
      std::uint32_t GetBindlessTextureCapacity() const override
      {
        return m_bindlessReady ? m_bindlessAllocator.Capacity() : 0u;
      }
      std::uint32_t GetBindlessTextureIndex(Texture texture) const override
      {
        if (!m_bindlessReady || !texture)
          return kInvalidBindlessIndex;
        auto it = m_textures.find(texture.id);
        return it != m_textures.end() ? it->second.bindlessIndex : kInvalidBindlessIndex;
      }

    private:
      static constexpr uint32_t kFrames = 2;
      static constexpr size_t kMaxBatchVertices = 131072;
      static constexpr uint64_t kVertexBufferBytes = sizeof(Vertex) * kMaxBatchVertices;
      static constexpr uint32_t kDescriptorPoolChunkSize = 1024;
#ifdef _WIN32
      GLFWwindow *m_window = nullptr;
      bool m_glfwReady = false;
#elif defined(__ANDROID__)
      ::android_app *m_pAndroidApp = nullptr;
      ANativeWindow *m_pAndroidWindow = nullptr;
      bool m_bAndroidDestroyRequested = false;
      bool m_bAndroidSurfaceDirty = false;
      bool m_bAndroidSwapchainDirty = false;
      Vec2 m_v2PointerPosition{};
      SafeAreaInsets m_oAndroidSafeInsets{};
      std::array<TouchPoint, kMaxTouches> m_aoAndroidTouches{};
#endif
      bool m_ready = false, m_recording = false, m_renderTargetRecording = false, m_targetFlip = false;
      WindowDesc m_windowDesc{};
      VkInstance m_instance = VK_NULL_HANDLE;
      VkDebugUtilsMessengerEXT m_debugMessenger = VK_NULL_HANDLE;
      VkSurfaceKHR m_surface = VK_NULL_HANDLE;
      VkPhysicalDevice m_physical = VK_NULL_HANDLE;
      VkDevice m_device = VK_NULL_HANDLE;
      VkQueue m_graphicsQueue = VK_NULL_HANDLE, m_presentQueue = VK_NULL_HANDLE;
      QueueFamilies m_families{};
      VkSwapchainKHR m_swapchain = VK_NULL_HANDLE;
      VkFormat m_format = VK_FORMAT_UNDEFINED;
      VkExtent2D m_extent{}, m_targetExtent{};
      std::vector<VkImage> m_images;
      std::vector<VkImageView> m_imageViews;
      std::vector<VkFramebuffer> m_framebuffers;
      VkRenderPass m_screenRenderPass = VK_NULL_HANDLE, m_targetRenderPass = VK_NULL_HANDLE;
      VkDescriptorSetLayout m_descriptorLayout = VK_NULL_HANDLE;
      std::vector<VkDescriptorPool> m_descriptorPools;
      VkDescriptorPool m_imguiDescriptorPool = VK_NULL_HANDLE;
      bool m_bImGuiInitialized = false;
      bool m_bImGuiGlfwInitialized = false;
      VkPipelineLayout m_pipelineLayout = VK_NULL_HANDLE, m_triangleLayout = VK_NULL_HANDLE;
      std::array<VkPipeline, 3> m_pipelines{};
      std::array<VkPipeline, 3> m_targetPipelines{};
      VkPipeline m_trianglePipeline = VK_NULL_HANDLE;
      VkCommandPool m_commandPool = VK_NULL_HANDLE;
      VkCommandBuffer m_commands[kFrames]{}, m_activeCommand = VK_NULL_HANDLE;
      VkCommandBuffer m_renderTargetCommand = VK_NULL_HANDLE;
      VkSemaphore m_imageAvailable[kFrames]{};
      std::vector<VkSemaphore> m_renderFinished;
      VkFence m_fences[kFrames]{};
      VkFence m_renderTargetFence = VK_NULL_HANDLE;
      bool m_renderTargetSubmitted = false;
      uint64_t m_screenSubmitSerial = 0, m_completedScreenSerial = 0;
      uint64_t m_rtSubmitSerial = 0, m_completedRtSerial = 0;
      uint64_t m_slotSerial[kFrames]{};
      uint32_t m_liveMemoryAllocations = 0, m_maxMemoryAllocations = 4096;
      bool m_memoryWarned = false;
      std::deque<DeferredDelete> m_deferredDeletes;
      VkBuffer m_vertexBuffers[kFrames]{};
      VkDeviceMemory m_vertexMemory[kFrames]{};
      void *m_vertexMapped[kFrames]{};
      VkBuffer m_renderTargetVertexBuffer = VK_NULL_HANDLE;
      VkDeviceMemory m_renderTargetVertexMemory = VK_NULL_HANDLE;
      void *m_renderTargetVertexMapped = nullptr;
      uint32_t m_imageIndex = 0, m_frame = 0;
      size_t m_vertexCount = 0, m_bufferOffset = 0;
      uint64_t m_nextTexture = 0, m_nextShader = 0, m_activeShader = 0, m_batchTexture = 0;
      uint64_t m_activeRenderTarget = 0;
      Texture m_whiteTexture{};
      Texture m_fontTexture{};
      BlendMode m_blendMode = BlendMode::Alpha;
      std::vector<Vertex> m_vertices;
      std::vector<Rect> m_scissors;
      std::unordered_map<uint64_t, TextureResource> m_textures;
      std::unordered_map<uint64_t, ShaderResource> m_shaders;
      std::array<bool, (size_t)Key::Count> m_keyDown{}, m_keyPrevious{};
      std::array<bool, (size_t)MouseButton::Count> m_mouseDown{}, m_mousePrevious{};
      std::deque<int> m_charQueue;
      std::chrono::steady_clock::time_point m_started{}, m_lastFrame{}, m_cpuFrameStart{};
      float m_cpuFrameTimeMs = 0.0f;
      unsigned int m_targetFps = 0;
      float m_frameTime = 1.0f / 60.0f;

      // 3D RHI state (F0-03) and bindless descriptor indexing (F0-04).
      static constexpr uint32_t kMaxStorageSlots = kMaxStorageBufferSlots;
      static constexpr uint32_t kStorageSetsPerFrame = 256;
      static constexpr uint32_t kMaxPushConstantBytes = 128;
      static constexpr VkFormat kDepthFormat = VK_FORMAT_D32_SFLOAT;
      uint32_t m_instanceApiVersion = VK_API_VERSION_1_0;
      uint32_t m_deviceApiVersion = VK_API_VERSION_1_0;
      bool m_3dReady = false, m_negativeViewport = false, m_wireframeSupported = false;
      bool m_supportsBC = false, m_supportsAstcLdr = false;
      bool m_bindlessSupported = false, m_bindlessReady = false;
      uint32_t m_bindlessCapacity = 0;
      bool m_scene3DActive = false, m_storageDirty = true, m_b2DPassSuspended = false;
      VkRenderPass m_scene3DPass[2]{}; // [0] keeps color (LOAD), [1] clears color.
      VkRenderPass m_scene3DReadOnlyDepthPass[2]{}; // F6-03a: simultaneous read-only depth test + fragment sampling.
      VkRenderPass m_offscreenPass[2]{}; // Viewport target (F2-02): same layout as m_scene3DPass, [0] LOAD, [1] CLEAR.
      VkRenderPass m_offscreenReadOnlyDepthPass[2]{}; // F6-03a: offscreen read-only depth pass.
      VkRenderPass m_depthOnlyPass[2]{}; // Depth-only target (F3-03a shadow map): [0] LOAD, [1] CLEAR; StoreOp = STORE.
      VkRenderPass m_resumePass = VK_NULL_HANDLE;
      SRhiBarrierStats m_oBarrierStats{};
      DepthResource m_depth[kFrames]{};
      std::vector<VkFramebuffer> m_sceneFramebuffers; // imageCount * kFrames, created lazily.
      VkDescriptorSetLayout m_storageLayout = VK_NULL_HANDLE;
      VkDescriptorSetLayout m_bindlessLayout = VK_NULL_HANDLE;
      VkDescriptorPool m_bindlessPool = VK_NULL_HANDLE;
      VkDescriptorSet m_bindlessSet = VK_NULL_HANDLE;
      CBindlessSlotAllocator m_bindlessAllocator{};
      VkPipelineLayout m_layout3D = VK_NULL_HANDLE;
      VkDescriptorPool m_storagePools[kFrames]{};
      VkDescriptorSet m_storageSet = VK_NULL_HANDLE;
      BufferResource m_dummyStorage{};
      BufferRange m_storageRanges[kMaxStorageSlots]{};
      std::unordered_map<uint64_t, BufferResource> m_buffers;
      std::unordered_map<uint64_t, Pipeline3DResource> m_pipelines3D;
      uint64_t m_nextBuffer = 0, m_nextPipeline3D = 0, m_boundPipeline3D = 0;

      bool SupportsDeviceExtension(VkPhysicalDevice device, const char *name) const
      {
        uint32_t extCount = 0;
        if (vkEnumerateDeviceExtensionProperties(device, nullptr, &extCount, nullptr) != VK_SUCCESS || extCount == 0)
          return false;
        std::vector<VkExtensionProperties> extensions(extCount);
        if (vkEnumerateDeviceExtensionProperties(device, nullptr, &extCount, extensions.data()) != VK_SUCCESS)
          return false;
        return std::any_of(extensions.begin(), extensions.end(), [name](const VkExtensionProperties &ext)
        {
          return std::strcmp(ext.extensionName, name) == 0;
        });
      }
      void DestroyBufferResource(BufferResource &r)
      {
        if (r.buffer)
          vkDestroyBuffer(m_device, r.buffer, nullptr);
        if (r.mapped)
          vkUnmapMemory(m_device, r.memory);
        FreeDeviceMemory(r.memory);
        r = BufferResource{};
      }
      void DestroyDeferred(DeferredDelete &entry)
      {
        DestroyShaderResource(entry.shader);
        DestroyTextureResource(entry.texture);
        DestroyBufferResource(entry.buffer);
        if (entry.pipeline3d)
          vkDestroyPipeline(m_device, entry.pipeline3d, nullptr);
        entry.pipeline3d = VK_NULL_HANDLE;
      }
      // Builds (or lazily rebuilds) the 2D batcher pipelines of a user shader.
      bool EnsureShaderPipelines(ShaderResource &shader)
      {
        if (shader.pipelines[0])
          return true;
        try
        {
          for (int i = 0; i < 3; ++i)
          {
            shader.pipelines[i] = CreateGraphicsPipeline(shader.vertexPath, shader.fragmentPath, m_screenRenderPass,
                                                         m_pipelineLayout, true, (BlendMode)i);
            shader.targetPipelines[i] = CreateGraphicsPipeline(shader.vertexPath, shader.fragmentPath,
                                                               m_targetRenderPass, m_pipelineLayout, true, (BlendMode)i);
          }
          return true;
        }
        catch (const std::exception &e)
        {
          for (auto &p : shader.pipelines)
          {
            if (p)
              vkDestroyPipeline(m_device, p, nullptr);
            p = VK_NULL_HANDLE;
          }
          for (auto &p : shader.targetPipelines)
          {
            if (p)
              vkDestroyPipeline(m_device, p, nullptr);
            p = VK_NULL_HANDLE;
          }
          std::cerr << "Shader pipeline: " << e.what() << '\n';
          return false;
        }
      }
      // bOffscreen: color attachment lives in COLOR_ATTACHMENT_OPTIMAL (graph barriers handle ShaderRead).
      // bDepthReadOnly: depth attachment stays in DEPTH_STENCIL_READ_ONLY_OPTIMAL for simultaneous test + sample.
      VkRenderPass CreateScene3DPass(bool bClearColor, bool bOffscreen = false, bool bDepthReadOnly = false)
      {
        VkAttachmentDescription aAttachments[2]{};
        aAttachments[0].format = m_format;
        aAttachments[0].samples = VK_SAMPLE_COUNT_1_BIT;
        aAttachments[0].loadOp = bClearColor ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
        aAttachments[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        aAttachments[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        aAttachments[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        // The screen pass always ends in PRESENT_SRC_KHR, so the 3D pass continues from that layout.
        aAttachments[0].initialLayout =
            bOffscreen ? VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
        aAttachments[0].finalLayout =
            bOffscreen ? VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
        aAttachments[1].format = kDepthFormat;
        aAttachments[1].samples = VK_SAMPLE_COUNT_1_BIT;
        aAttachments[1].loadOp = bDepthReadOnly ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_CLEAR;
        aAttachments[1].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        aAttachments[1].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        aAttachments[1].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        aAttachments[1].initialLayout =
            bDepthReadOnly ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED;
        aAttachments[1].finalLayout = bDepthReadOnly ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL
                                                     : VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        VkAttachmentReference colorRef{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        VkAttachmentReference depthRef{1, bDepthReadOnly ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL
                                                         : VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
        VkSubpassDescription sub{};
        sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        sub.colorAttachmentCount = 1;
        sub.pColorAttachments = &colorRef;
        sub.pDepthStencilAttachment = &depthRef;
        const VkPipelineStageFlags attachmentStages = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                                                      VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
                                                      VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
        VkSubpassDependency aDependencies[2]{};
        aDependencies[0].srcSubpass = VK_SUBPASS_EXTERNAL;
        aDependencies[0].dstSubpass = 0;
        aDependencies[0].srcStageMask = attachmentStages;
        aDependencies[0].dstStageMask = attachmentStages;
        aDependencies[0].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        aDependencies[0].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
                                         VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
                                         VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        aDependencies[1].srcSubpass = 0;
        aDependencies[1].dstSubpass = VK_SUBPASS_EXTERNAL;
        aDependencies[1].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        aDependencies[1].dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        aDependencies[1].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        aDependencies[1].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        VkRenderPassCreateInfo info{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
        info.attachmentCount = 2;
        info.pAttachments = aAttachments;
        info.subpassCount = 1;
        info.pSubpasses = &sub;
        info.dependencyCount = 2;
        info.pDependencies = aDependencies;
        VkRenderPass pass = VK_NULL_HANDLE;
        Check(vkCreateRenderPass(m_device, &info, nullptr, &pass), "vkCreateRenderPass scene3D");
        return pass;
      }
      VkRenderPass CreateDepthOnlyPass(bool bClearDepth)
      {
        // Preserves DEPTH_STENCIL_ATTACHMENT_OPTIMAL at both ends so explicit RenderGraph barriers own
        // SHADER_READ_ONLY_OPTIMAL <-> DEPTH_STENCIL_ATTACHMENT_OPTIMAL transitions without validation mismatch.
        VkAttachmentDescription oDepthAttachment{};
        oDepthAttachment.format = kDepthFormat;
        oDepthAttachment.samples = VK_SAMPLE_COUNT_1_BIT;
        oDepthAttachment.loadOp = bClearDepth ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
        oDepthAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        oDepthAttachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        oDepthAttachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        oDepthAttachment.initialLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        oDepthAttachment.finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

        VkAttachmentReference oDepthRef{0, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
        VkSubpassDescription oSub{};
        oSub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        oSub.colorAttachmentCount = 0;
        oSub.pColorAttachments = nullptr;
        oSub.pDepthStencilAttachment = &oDepthRef;

        VkRenderPassCreateInfo oInfo{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
        oInfo.attachmentCount = 1;
        oInfo.pAttachments = &oDepthAttachment;
        oInfo.subpassCount = 1;
        oInfo.pSubpasses = &oSub;
        oInfo.dependencyCount = 0;
        oInfo.pDependencies = nullptr;
        VkRenderPass hPass = VK_NULL_HANDLE;
        Check(vkCreateRenderPass(m_device, &oInfo, nullptr, &hPass), "vkCreateRenderPass depthOnly");
        return hPass;
      }
      void Create3DPasses()
      {
        m_scene3DPass[0] = CreateScene3DPass(false, false, false);
        m_scene3DPass[1] = CreateScene3DPass(true, false, false);
        m_scene3DReadOnlyDepthPass[0] = CreateScene3DPass(false, false, true);
        m_scene3DReadOnlyDepthPass[1] = CreateScene3DPass(true, false, true);
        m_offscreenPass[0] = CreateScene3DPass(false, true, false);
        m_offscreenPass[1] = CreateScene3DPass(true, true, false);
        m_offscreenReadOnlyDepthPass[0] = CreateScene3DPass(false, true, true);
        m_offscreenReadOnlyDepthPass[1] = CreateScene3DPass(true, true, true);
        m_depthOnlyPass[0] = CreateDepthOnlyPass(false);
        m_depthOnlyPass[1] = CreateDepthOnlyPass(true);
        // 2D resume pass after a 3D scene: compatible with m_screenRenderPass (same format/samples), keeps contents.
        m_resumePass = CreateRenderPass(m_format, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
                                        VK_ATTACHMENT_LOAD_OP_LOAD);
      }
      void Destroy3DPasses()
      {
        for (VkRenderPass &pass : m_scene3DPass)
        {
          if (pass)
            vkDestroyRenderPass(m_device, pass, nullptr);
          pass = VK_NULL_HANDLE;
        }
        for (VkRenderPass &pass : m_scene3DReadOnlyDepthPass)
        {
          if (pass)
            vkDestroyRenderPass(m_device, pass, nullptr);
          pass = VK_NULL_HANDLE;
        }
        for (VkRenderPass &pass : m_offscreenPass)
        {
          if (pass)
            vkDestroyRenderPass(m_device, pass, nullptr);
          pass = VK_NULL_HANDLE;
        }
        for (VkRenderPass &pass : m_offscreenReadOnlyDepthPass)
        {
          if (pass)
            vkDestroyRenderPass(m_device, pass, nullptr);
          pass = VK_NULL_HANDLE;
        }
        for (VkRenderPass &pass : m_depthOnlyPass)
        {
          if (pass)
            vkDestroyRenderPass(m_device, pass, nullptr);
          pass = VK_NULL_HANDLE;
        }
        if (m_resumePass)
          vkDestroyRenderPass(m_device, m_resumePass, nullptr);
        m_resumePass = VK_NULL_HANDLE;
      }
      void Create3DResources()
      {
        m_3dReady = false;
        if (!m_negativeViewport)
        {
          std::cerr << "[Vulkan] VK_KHR_maintenance1 unavailable; 3D RHI disabled\n";
          return;
        }
        VkFormatProperties depthProps{};
        vkGetPhysicalDeviceFormatProperties(m_physical, kDepthFormat, &depthProps);
        if (!(depthProps.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT))
        {
          std::cerr << "[Vulkan] D32_SFLOAT depth attachments unsupported; 3D RHI disabled\n";
          return;
        }
        try
        {
          VkDescriptorSetLayoutBinding aBindings[kMaxStorageSlots]{};
          for (uint32_t i = 0; i < kMaxStorageSlots; ++i)
          {
            aBindings[i].binding = i;
            aBindings[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            aBindings[i].descriptorCount = 1;
            aBindings[i].stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
          }
          VkDescriptorSetLayoutCreateInfo setLayout{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
          setLayout.bindingCount = kMaxStorageSlots;
          setLayout.pBindings = aBindings;
          Check(vkCreateDescriptorSetLayout(m_device, &setLayout, nullptr, &m_storageLayout),
                "vkCreateDescriptorSetLayout storage");
          CreateBindlessResources();
          VkPushConstantRange range{};
          range.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
          range.size = kMaxPushConstantBytes;
          VkDescriptorSetLayout aSetLayouts[2] = {m_storageLayout, m_bindlessLayout};
          VkPipelineLayoutCreateInfo layout{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
          layout.setLayoutCount = m_bindlessReady ? 2u : 1u;
          layout.pSetLayouts = aSetLayouts;
          layout.pushConstantRangeCount = 1;
          layout.pPushConstantRanges = &range;
          Check(vkCreatePipelineLayout(m_device, &layout, nullptr, &m_layout3D), "vkCreatePipelineLayout 3D");
          VkDescriptorPoolSize poolSize{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, kStorageSetsPerFrame * kMaxStorageSlots};
          VkDescriptorPoolCreateInfo pool{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
          pool.maxSets = kStorageSetsPerFrame;
          pool.poolSizeCount = 1;
          pool.pPoolSizes = &poolSize;
          for (uint32_t i = 0; i < kFrames; ++i)
            Check(vkCreateDescriptorPool(m_device, &pool, nullptr, &m_storagePools[i]), "vkCreateDescriptorPool storage");
          // Unbound storage slots point at this zeroed buffer so every descriptor in the set is always valid.
          m_dummyStorage.size = kRingMinAlignment;
          CreateBuffer(m_dummyStorage.size, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                       VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                       m_dummyStorage.buffer, m_dummyStorage.memory);
          Check(vkMapMemory(m_device, m_dummyStorage.memory, 0, m_dummyStorage.size, 0, &m_dummyStorage.mapped),
                "vkMapMemory dummy storage");
          std::memset(m_dummyStorage.mapped, 0, m_dummyStorage.size);
          Create3DPasses();
          m_3dReady = true;
        }
        catch (const std::exception &e)
        {
          std::cerr << "[Vulkan] 3D RHI initialization failed: " << e.what() << '\n';
          Destroy3DResources();
        }
      }
      void CreateBindlessResources()
      {
        m_bindlessReady = false;
        if (!m_bindlessSupported || m_bindlessCapacity == 0)
          return;
        try
        {
          VkDescriptorSetLayoutBinding oBinding{};
          oBinding.binding = 0;
          oBinding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
          oBinding.descriptorCount = m_bindlessCapacity;
          oBinding.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

          const VkDescriptorBindingFlags uFlags =
              VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT | VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT;
          VkDescriptorSetLayoutBindingFlagsCreateInfo oBindingFlags{
              VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO};
          oBindingFlags.bindingCount = 1;
          oBindingFlags.pBindingFlags = &uFlags;

          VkDescriptorSetLayoutCreateInfo oLayoutInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
          oLayoutInfo.pNext = &oBindingFlags;
          oLayoutInfo.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT;
          oLayoutInfo.bindingCount = 1;
          oLayoutInfo.pBindings = &oBinding;
          Check(vkCreateDescriptorSetLayout(m_device, &oLayoutInfo, nullptr, &m_bindlessLayout),
                "vkCreateDescriptorSetLayout bindless");

          VkDescriptorPoolSize oPoolSize{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, m_bindlessCapacity};
          VkDescriptorPoolCreateInfo oPoolInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
          oPoolInfo.flags = VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT;
          oPoolInfo.maxSets = 1;
          oPoolInfo.poolSizeCount = 1;
          oPoolInfo.pPoolSizes = &oPoolSize;
          Check(vkCreateDescriptorPool(m_device, &oPoolInfo, nullptr, &m_bindlessPool),
                "vkCreateDescriptorPool bindless");

          VkDescriptorSetAllocateInfo oAlloc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
          oAlloc.descriptorPool = m_bindlessPool;
          oAlloc.descriptorSetCount = 1;
          oAlloc.pSetLayouts = &m_bindlessLayout;
          Check(vkAllocateDescriptorSets(m_device, &oAlloc, &m_bindlessSet), "vkAllocateDescriptorSets bindless");

          if (!m_bindlessAllocator.Initialize(m_bindlessCapacity))
            throw std::runtime_error("CBindlessSlotAllocator::Initialize failed");
          m_bindlessReady = true;

          // Register any textures created earlier during initialization (e.g. white and default font textures).
          for (auto &pair : m_textures)
          {
            RegisterBindlessTexture(pair.second);
            if (pair.first == m_whiteTexture.id)
              m_whiteTexture.bindlessIndex = pair.second.bindlessIndex;
            else if (pair.first == m_fontTexture.id)
              m_fontTexture.bindlessIndex = pair.second.bindlessIndex;
          }
        }
        catch (const std::exception &e)
        {
          std::cerr << "[Vulkan] Bindless initialization failed: " << e.what() << '\n';
          DestroyBindlessResources();
        }
      }
      void DestroyBindlessResources()
      {
        m_bindlessReady = false;
        m_bindlessSet = VK_NULL_HANDLE;
        m_bindlessAllocator.Reset();
        if (m_bindlessPool)
          vkDestroyDescriptorPool(m_device, m_bindlessPool, nullptr);
        m_bindlessPool = VK_NULL_HANDLE;
        if (m_bindlessLayout)
          vkDestroyDescriptorSetLayout(m_device, m_bindlessLayout, nullptr);
        m_bindlessLayout = VK_NULL_HANDLE;
      }
      void WriteBindlessTexture(uint32_t uIndex, VkImageView view, VkSampler sampler,
                                VkImageLayout eLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL)
      {
        if (!m_bindlessReady || !m_bindlessSet || uIndex >= m_bindlessAllocator.Capacity() || !view || !sampler)
          return;
        VkDescriptorImageInfo oImage{};
        oImage.sampler = sampler;
        oImage.imageView = view;
        oImage.imageLayout = eLayout;
        VkWriteDescriptorSet oWrite{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        oWrite.dstSet = m_bindlessSet;
        oWrite.dstBinding = 0;
        oWrite.dstArrayElement = uIndex;
        oWrite.descriptorCount = 1;
        oWrite.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        oWrite.pImageInfo = &oImage;
        vkUpdateDescriptorSets(m_device, 1, &oWrite, 0, nullptr);
      }
      void RegisterBindlessTexture(TextureResource &r,
                                   VkImageLayout eLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL)
      {
        if (!m_bindlessReady || r.bindlessIndex != kInvalidBindlessIndex)
          return;
        const uint32_t uIndex = m_bindlessAllocator.Allocate();
        if (uIndex == kInvalidBindlessIndex)
        {
          std::cerr << "[Vulkan] Bindless texture table is full (" << m_bindlessAllocator.Capacity() << ")\n";
          return;
        }
        r.bindlessIndex = uIndex;
        WriteBindlessTexture(uIndex, r.view, r.sampler, eLayout);
      }
      void Destroy3DResources()
      {
        m_3dReady = false;
        m_scene3DActive = false;
        m_boundPipeline3D = 0;
        m_storageSet = VK_NULL_HANDLE;
        for (auto &pair : m_pipelines3D)
          if (pair.second.pipeline)
            vkDestroyPipeline(m_device, pair.second.pipeline, nullptr);
        m_pipelines3D.clear();
        for (auto &pair : m_buffers)
          DestroyBufferResource(pair.second);
        m_buffers.clear();
        DestroyBufferResource(m_dummyStorage);
        DestroySwapchainResources3D();
        Destroy3DPasses();
        for (VkDescriptorPool &pool : m_storagePools)
        {
          if (pool)
            vkDestroyDescriptorPool(m_device, pool, nullptr);
          pool = VK_NULL_HANDLE;
        }
        if (m_layout3D)
          vkDestroyPipelineLayout(m_device, m_layout3D, nullptr);
        m_layout3D = VK_NULL_HANDLE;
        if (m_storageLayout)
          vkDestroyDescriptorSetLayout(m_device, m_storageLayout, nullptr);
        m_storageLayout = VK_NULL_HANDLE;
        DestroyBindlessResources();
      }
      // Depth images and scene framebuffers depend on the swapchain extent/images.
      void DestroySwapchainResources3D()
      {
        for (VkFramebuffer &fb : m_sceneFramebuffers)
          if (fb)
            vkDestroyFramebuffer(m_device, fb, nullptr);
        m_sceneFramebuffers.clear();
        for (DepthResource &depth : m_depth)
        {
          if (depth.bindlessIndex != kInvalidBindlessIndex)
            m_bindlessAllocator.Free(depth.bindlessIndex);
          if (depth.sampler)
            vkDestroySampler(m_device, depth.sampler, nullptr);
          if (depth.view)
            vkDestroyImageView(m_device, depth.view, nullptr);
          if (depth.image)
            vkDestroyImage(m_device, depth.image, nullptr);
          FreeDeviceMemory(depth.memory);
          depth = DepthResource{};
        }
      }
      // Called after a swapchain format change (device is idle): rebuild format dependent 3D objects.
      void Rebuild3DForFormat()
      {
        try
        {
          Destroy3DPasses();
          Create3DPasses();
          for (auto &pair : m_pipelines3D)
          {
            if (pair.second.pipeline)
              vkDestroyPipeline(m_device, pair.second.pipeline, nullptr);
            pair.second.pipeline = CreatePipeline3DObject(pair.second);
          }
        }
        catch (const std::exception &e)
        {
          std::cerr << "[Vulkan] Rebuilding 3D resources failed: " << e.what() << '\n';
          m_3dReady = false;
        }
      }
      void BeginFrame3D()
      {
        m_scene3DActive = false;
        m_boundPipeline3D = 0;
        m_storageSet = VK_NULL_HANDLE;
        m_storageDirty = true;
        if (!m_3dReady)
          return;
        // The slot fence has been waited on: its descriptor pool and ring regions are free again.
        vkResetDescriptorPool(m_device, m_storagePools[m_frame], 0);
        for (auto &pair : m_buffers)
          if (pair.second.ring)
            pair.second.allocator.BeginFrame(m_frame);
      }
      void EnsureDepth(uint32_t uFrame)
      {
        DepthResource &depth = m_depth[uFrame];
        if (depth.image)
          return;
        try
        {
          VkImageCreateInfo image{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
          image.imageType = VK_IMAGE_TYPE_2D;
          image.extent = {m_extent.width, m_extent.height, 1};
          image.mipLevels = 1;
          image.arrayLayers = 1;
          image.format = kDepthFormat;
          image.tiling = VK_IMAGE_TILING_OPTIMAL;
          image.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
          image.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
                        VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
          image.samples = VK_SAMPLE_COUNT_1_BIT;
          image.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
          Check(vkCreateImage(m_device, &image, nullptr, &depth.image), "vkCreateImage depth");
          VkMemoryRequirements req{};
          vkGetImageMemoryRequirements(m_device, depth.image, &req);
          VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
          alloc.allocationSize = req.size;
          alloc.memoryTypeIndex = FindMemoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
          AllocateDeviceMemory(alloc, depth.memory, "vkAllocateMemory depth");
          Check(vkBindImageMemory(m_device, depth.image, depth.memory, 0), "vkBindImageMemory depth");
          VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
          view.image = depth.image;
          view.viewType = VK_IMAGE_VIEW_TYPE_2D;
          view.format = kDepthFormat;
          view.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
          view.subresourceRange.levelCount = 1;
          view.subresourceRange.layerCount = 1;
          Check(vkCreateImageView(m_device, &view, nullptr, &depth.view), "vkCreateImageView depth");
          VkSamplerCreateInfo sampler{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
          sampler.magFilter = VK_FILTER_NEAREST;
          sampler.minFilter = VK_FILTER_NEAREST;
          sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
          sampler.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
          sampler.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
          sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
          Check(vkCreateSampler(m_device, &sampler, nullptr, &depth.sampler), "vkCreateSampler default depth");
          depth.textureId = ++m_nextTexture;
          if (m_bindlessReady)
          {
            const uint32_t uIdx = m_bindlessAllocator.Allocate();
            if (uIdx != kInvalidBindlessIndex)
            {
              depth.bindlessIndex = uIdx;
              WriteBindlessTexture(uIdx, depth.view, depth.sampler,
                                   VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
            }
          }
        }
        catch (...)
        {
          if (depth.bindlessIndex != kInvalidBindlessIndex)
            m_bindlessAllocator.Free(depth.bindlessIndex);
          if (depth.sampler)
            vkDestroySampler(m_device, depth.sampler, nullptr);
          if (depth.view)
            vkDestroyImageView(m_device, depth.view, nullptr);
          if (depth.image)
            vkDestroyImage(m_device, depth.image, nullptr);
          FreeDeviceMemory(depth.memory);
          depth = DepthResource{};
          throw;
        }
      }
      VkFramebuffer GetSceneFramebuffer(uint32_t uImage, uint32_t uFrame)
      {
        if (m_sceneFramebuffers.size() != m_imageViews.size() * kFrames)
        {
          for (VkFramebuffer &fb : m_sceneFramebuffers)
            if (fb)
              vkDestroyFramebuffer(m_device, fb, nullptr);
          m_sceneFramebuffers.assign(m_imageViews.size() * kFrames, VK_NULL_HANDLE);
        }
        VkFramebuffer &framebuffer = m_sceneFramebuffers[uImage * kFrames + uFrame];
        if (!framebuffer)
        {
          VkImageView aViews[2] = {m_imageViews[uImage], m_depth[uFrame].view};
          VkFramebufferCreateInfo fb{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
          fb.renderPass = m_scene3DPass[0];
          fb.attachmentCount = 2;
          fb.pAttachments = aViews;
          fb.width = m_extent.width;
          fb.height = m_extent.height;
          fb.layers = 1;
          Check(vkCreateFramebuffer(m_device, &fb, nullptr, &framebuffer), "vkCreateFramebuffer scene3D");
        }
        return framebuffer;
      }
      // Allocates (when bindings changed) and binds the storage descriptor set. Unbound or stale slots use the dummy buffer.
      bool PrepareStorageSet()
      {
        if (!m_storageDirty && m_storageSet)
          return true;
        VkDescriptorSetAllocateInfo alloc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        alloc.descriptorPool = m_storagePools[m_frame];
        alloc.descriptorSetCount = 1;
        alloc.pSetLayouts = &m_storageLayout;
        VkDescriptorSet set = VK_NULL_HANDLE;
        if (vkAllocateDescriptorSets(m_device, &alloc, &set) != VK_SUCCESS)
        {
          std::cerr << "[Vulkan] Storage descriptor pool exhausted for this frame; skipping draw\n";
          return false;
        }
        VkDescriptorBufferInfo aInfos[kMaxStorageSlots]{};
        VkWriteDescriptorSet aWrites[kMaxStorageSlots]{};
        for (uint32_t i = 0; i < kMaxStorageSlots; ++i)
        {
          aInfos[i].buffer = m_dummyStorage.buffer;
          aInfos[i].offset = 0;
          aInfos[i].range = m_dummyStorage.size;
          const BufferRange &range = m_storageRanges[i];
          auto it = m_buffers.find(range.buffer.id);
          if (it != m_buffers.end() && it->second.usage == BufferUsage::Storage && range.offset < it->second.size)
          {
            aInfos[i].buffer = it->second.buffer;
            aInfos[i].offset = range.offset;
            aInfos[i].range = range.size ? std::min<VkDeviceSize>(range.size, it->second.size - range.offset)
                                         : VK_WHOLE_SIZE;
          }
          aWrites[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
          aWrites[i].dstSet = set;
          aWrites[i].dstBinding = i;
          aWrites[i].descriptorCount = 1;
          aWrites[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
          aWrites[i].pBufferInfo = &aInfos[i];
        }
        vkUpdateDescriptorSets(m_device, kMaxStorageSlots, aWrites, 0, nullptr);
        vkCmdBindDescriptorSets(m_activeCommand, VK_PIPELINE_BIND_POINT_GRAPHICS, m_layout3D, 0, 1, &set, 0, nullptr);
        m_storageSet = set;
        m_storageDirty = false;
        return true;
      }
      VkPipeline CreatePipeline3DObject(const Pipeline3DResource &resource)
      {
        const PipelineDesc3D &desc = resource.desc;
        if (desc.hasColorAttachment && resource.fragmentPath.empty())
          throw std::runtime_error("Color 3D pipeline requires a fragment shader");
        VkShaderModule vs = CreateShaderModule(resource.vertexPath), fs = VK_NULL_HANDLE;
        if (!resource.fragmentPath.empty())
        {
          try
          {
            fs = CreateShaderModule(resource.fragmentPath);
          }
          catch (...)
          {
            vkDestroyShaderModule(m_device, vs, nullptr);
            throw;
          }
        }
        VkPipelineShaderStageCreateInfo stages[2]{};
        uint32_t stageCount = 1;
        stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
        stages[0].module = vs;
        stages[0].pName = "main";
        if (fs)
        {
          stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
          stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
          stages[1].module = fs;
          stages[1].pName = "main";
          stageCount = 2;
        }
        VkVertexInputBindingDescription binding{0, desc.vertexStride, VK_VERTEX_INPUT_RATE_VERTEX};
        VkVertexInputAttributeDescription aAttrs[kMaxVertexAttributes]{};
        for (uint32_t i = 0; i < desc.attributeCount; ++i)
        {
          aAttrs[i].location = desc.attributes[i].location;
          aAttrs[i].binding = 0;
          aAttrs[i].offset = desc.attributes[i].offset;
          switch (desc.attributes[i].format)
          {
          case VertexFormat::Float1:
            aAttrs[i].format = VK_FORMAT_R32_SFLOAT;
            break;
          case VertexFormat::Float2:
            aAttrs[i].format = VK_FORMAT_R32G32_SFLOAT;
            break;
          case VertexFormat::Float3:
            aAttrs[i].format = VK_FORMAT_R32G32B32_SFLOAT;
            break;
          case VertexFormat::Float4:
            aAttrs[i].format = VK_FORMAT_R32G32B32A32_SFLOAT;
            break;
          case VertexFormat::UByte4Norm:
            aAttrs[i].format = VK_FORMAT_R8G8B8A8_UNORM;
            break;
          case VertexFormat::UShort4:
            aAttrs[i].format = VK_FORMAT_R16G16B16A16_UINT;
            break;
          }
        }
        VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        if (desc.vertexStride == 0 && desc.attributeCount == 0)
        {
          vi.vertexBindingDescriptionCount = 0;
          vi.pVertexBindingDescriptions = nullptr;
          vi.vertexAttributeDescriptionCount = 0;
          vi.pVertexAttributeDescriptions = nullptr;
        }
        else
        {
          vi.vertexBindingDescriptionCount = 1;
          vi.pVertexBindingDescriptions = &binding;
          vi.vertexAttributeDescriptionCount = desc.attributeCount;
          vi.pVertexAttributeDescriptions = aAttrs;
        }
        VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        ia.topology = (desc.topology == PrimitiveTopology::LineList) ? VK_PRIMITIVE_TOPOLOGY_LINE_LIST
                                                                     : VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        vp.viewportCount = 1;
        vp.scissorCount = 1;
        VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        rs.polygonMode = (desc.raster.wireframe && m_wireframeSupported) ? VK_POLYGON_MODE_LINE : VK_POLYGON_MODE_FILL;
        rs.lineWidth = 1.0f;
        rs.cullMode = desc.raster.cull == CullMode::Back    ? VK_CULL_MODE_BACK_BIT
                      : desc.raster.cull == CullMode::Front ? VK_CULL_MODE_FRONT_BIT
                                                            : VK_CULL_MODE_NONE;
        // CCW stays the front face because the negative viewport height already compensates the Y flip.
        rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
        const bool bEnableDepthBias = (desc.raster.depthBiasConstant != 0.0f) || (desc.raster.depthBiasSlope != 0.0f);
        rs.depthBiasEnable = bEnableDepthBias ? VK_TRUE : VK_FALSE;
        rs.depthBiasConstantFactor = desc.raster.depthBiasConstant;
        rs.depthBiasSlopeFactor = desc.raster.depthBiasSlope;
        rs.depthBiasClamp = desc.raster.depthBiasClamp;
        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        const bool bDepth = desc.depth.format != DepthFormat::None;
        VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        ds.depthTestEnable = (bDepth && desc.depth.test) ? VK_TRUE : VK_FALSE;
        ds.depthWriteEnable = (bDepth && desc.depth.write) ? VK_TRUE : VK_FALSE;
        static const VkCompareOp aCompare[] = {VK_COMPARE_OP_NEVER,          VK_COMPARE_OP_LESS,
                                               VK_COMPARE_OP_EQUAL,          VK_COMPARE_OP_LESS_OR_EQUAL,
                                               VK_COMPARE_OP_GREATER,        VK_COMPARE_OP_NOT_EQUAL,
                                               VK_COMPARE_OP_GREATER_OR_EQUAL, VK_COMPARE_OP_ALWAYS};
        ds.depthCompareOp = aCompare[(size_t)desc.depth.compare];
        VkPipelineColorBlendAttachmentState blend{};
        blend.colorWriteMask = 0xf;
        if (desc.raster.blend != BlendMode::Opaque)
        {
          blend.blendEnable = VK_TRUE;
          if (desc.raster.blend == BlendMode::PremultipliedAlpha)
          {
            blend.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
            blend.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
          }
          else
          {
            blend.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
            blend.dstColorBlendFactor =
                desc.raster.blend == BlendMode::Additive ? VK_BLEND_FACTOR_ONE : VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
          }
          blend.colorBlendOp = VK_BLEND_OP_ADD;
          blend.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
          blend.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
          blend.alphaBlendOp = VK_BLEND_OP_ADD;
        }
        VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        cb.attachmentCount = desc.hasColorAttachment ? 1u : 0u;
        cb.pAttachments = desc.hasColorAttachment ? &blend : nullptr;
        VkDynamicState aDynamic[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dyn{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        dyn.dynamicStateCount = 2;
        dyn.pDynamicStates = aDynamic;
        VkGraphicsPipelineCreateInfo info{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        info.stageCount = stageCount;
        info.pStages = stages;
        info.pVertexInputState = &vi;
        info.pInputAssemblyState = &ia;
        info.pViewportState = &vp;
        info.pRasterizationState = &rs;
        info.pMultisampleState = &ms;
        info.pDepthStencilState = &ds;
        info.pColorBlendState = &cb;
        info.pDynamicState = &dyn;
        info.layout = m_layout3D;
        info.renderPass = desc.hasColorAttachment ? m_scene3DPass[0] : m_depthOnlyPass[0];
        VkPipeline pipeline = VK_NULL_HANDLE;
        VkResult result = vkCreateGraphicsPipelines(m_device, VK_NULL_HANDLE, 1, &info, nullptr, &pipeline);
        vkDestroyShaderModule(m_device, vs, nullptr);
        if (fs)
          vkDestroyShaderModule(m_device, fs, nullptr);
        Check(result, "vkCreateGraphicsPipelines 3D");
        return pipeline;
      }

      VkCommandBuffer AllocateCommand()
      {
        VkCommandBufferAllocateInfo alloc{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        alloc.commandPool = m_commandPool;
        alloc.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        alloc.commandBufferCount = 1;
        VkCommandBuffer cmd;
        Check(vkAllocateCommandBuffers(m_device, &alloc, &cmd), "vkAllocateCommandBuffers");
        return cmd;
      }
      VkCommandBuffer BeginImmediate()
      {
        VkCommandBuffer cmd = AllocateCommand();
        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        VkResult result = vkBeginCommandBuffer(cmd, &begin);
        if (result != VK_SUCCESS)
        {
          vkFreeCommandBuffers(m_device, m_commandPool, 1, &cmd);
          Check(result, "vkBeginCommandBuffer immediate");
        }
        return cmd;
      }
      void EndImmediate(VkCommandBuffer cmd)
      {
        VkResult result = vkEndCommandBuffer(cmd);
        if (result != VK_SUCCESS)
        {
          vkFreeCommandBuffers(m_device, m_commandPool, 1, &cmd);
          Check(result, "vkEndCommandBuffer immediate");
        }
        VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        submit.commandBufferCount = 1;
        submit.pCommandBuffers = &cmd;
        result = vkQueueSubmit(m_graphicsQueue, 1, &submit, VK_NULL_HANDLE);
        if (result != VK_SUCCESS)
        {
          vkFreeCommandBuffers(m_device, m_commandPool, 1, &cmd);
          Check(result, "vkQueueSubmit immediate");
        }
        Check(vkQueueWaitIdle(m_graphicsQueue), "vkQueueWaitIdle immediate");
        vkFreeCommandBuffers(m_device, m_commandPool, 1, &cmd);
      }
      void AllocateDeviceMemory(const VkMemoryAllocateInfo &alloc, VkDeviceMemory &outMemory, const char *operation)
      {
        Check(vkAllocateMemory(m_device, &alloc, nullptr, &outMemory), operation);
        ++m_liveMemoryAllocations;
        if (!m_memoryWarned && m_maxMemoryAllocations > 0 &&
            m_liveMemoryAllocations >= (m_maxMemoryAllocations * 3u) / 4u)
        {
          m_memoryWarned = true;
          std::cerr << "[Vulkan] Warning: live device memory allocations (" << m_liveMemoryAllocations
                    << ") reached 75% of device limit (" << m_maxMemoryAllocations
                    << "); consider texture atlasing or a sub-allocator\n";
        }
      }
      void FreeDeviceMemory(VkDeviceMemory &memory)
      {
        if (!memory)
          return;
        vkFreeMemory(m_device, memory, nullptr);
        memory = VK_NULL_HANDLE;
        if (m_liveMemoryAllocations > 0)
          --m_liveMemoryAllocations;
      }
      void CreateBuffer(VkDeviceSize size, VkBufferUsageFlags usage, VkMemoryPropertyFlags properties, VkBuffer &buffer,
                        VkDeviceMemory &memory)
      {
        buffer = VK_NULL_HANDLE;
        memory = VK_NULL_HANDLE;
        VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        info.size = size;
        info.usage = usage;
        info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        try
        {
          Check(vkCreateBuffer(m_device, &info, nullptr, &buffer), "vkCreateBuffer");
          VkMemoryRequirements req{};
          vkGetBufferMemoryRequirements(m_device, buffer, &req);
          VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
          alloc.allocationSize = req.size;
          alloc.memoryTypeIndex = FindMemoryType(req.memoryTypeBits, properties);
          AllocateDeviceMemory(alloc, memory, "vkAllocateMemory buffer");
          Check(vkBindBufferMemory(m_device, buffer, memory, 0), "vkBindBufferMemory");
        }
        catch (...)
        {
          if (buffer)
            vkDestroyBuffer(m_device, buffer, nullptr);
          FreeDeviceMemory(memory);
          buffer = VK_NULL_HANDLE;
          throw;
        }
      }
      uint32_t FindMemoryType(uint32_t bits, VkMemoryPropertyFlags properties)
      {
        VkPhysicalDeviceMemoryProperties mem{};
        vkGetPhysicalDeviceMemoryProperties(m_physical, &mem);
        for (uint32_t i = 0; i < mem.memoryTypeCount; ++i)
          if ((bits & (1u << i)) && (mem.memoryTypes[i].propertyFlags & properties) == properties)
            return i;
        throw std::runtime_error("No Vulkan memory type satisfies requested flags");
      }
      TextureResource CreateImageResource(int width, int height, VkImageUsageFlags usage, bool target,
                                          uint32_t mipLevels = 1, VkFormat format = VK_FORMAT_R8G8B8A8_UNORM)
      {
        TextureResource r;
        r.width = width;
        r.height = height;
        r.mipLevels = std::max(1u, mipLevels);
        r.renderTarget = target;
        r.format = format;
        VkImageCreateInfo image{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        image.imageType = VK_IMAGE_TYPE_2D;
        image.extent = {(uint32_t)width, (uint32_t)height, 1};
        image.mipLevels = r.mipLevels;
        image.arrayLayers = 1;
        image.format = r.format;
        image.tiling = VK_IMAGE_TILING_OPTIMAL;
        image.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        image.usage = usage;
        image.samples = VK_SAMPLE_COUNT_1_BIT;
        image.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        try
        {
          Check(vkCreateImage(m_device, &image, nullptr, &r.image), "vkCreateImage");
          VkMemoryRequirements req{};
          vkGetImageMemoryRequirements(m_device, r.image, &req);
          VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
          alloc.allocationSize = req.size;
          alloc.memoryTypeIndex = FindMemoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
          AllocateDeviceMemory(alloc, r.memory, "vkAllocateMemory image");
          Check(vkBindImageMemory(m_device, r.image, r.memory, 0), "vkBindImageMemory");
          VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
          view.image = r.image;
          view.viewType = VK_IMAGE_VIEW_TYPE_2D;
          view.format = r.format;
          view.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
          view.subresourceRange.levelCount = r.mipLevels;
          view.subresourceRange.layerCount = 1;
          Check(vkCreateImageView(m_device, &view, nullptr, &r.view), "vkCreateImageView texture");
          return r;
        }
        catch (...)
        {
          DestroyTextureResource(r);
          throw;
        }
      }
      void TransitionImage(VkCommandBuffer cmd, VkImage image, VkImageLayout oldLayout, VkImageLayout newLayout,
                           VkPipelineStageFlags srcStage, VkPipelineStageFlags dstStage, VkAccessFlags srcAccess,
                           VkAccessFlags dstAccess, uint32_t mipLevels = 1,
                           VkImageAspectFlags aspectMask = VK_IMAGE_ASPECT_COLOR_BIT)
      {
        VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        barrier.oldLayout = oldLayout;
        barrier.newLayout = newLayout;
        barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.image = image;
        barrier.subresourceRange.aspectMask = aspectMask;
        barrier.subresourceRange.levelCount = std::max(1u, mipLevels);
        barrier.subresourceRange.layerCount = 1;
        barrier.srcAccessMask = srcAccess;
        barrier.dstAccessMask = dstAccess;
        vkCmdPipelineBarrier(cmd, srcStage, dstStage, 0, 0, nullptr, 0, nullptr, 1, &barrier);
      }
      void CreateSampler(TextureResource &r, Filter filter, uint32_t mipLevels = 1, bool repeatAddress = false)
      {
        VkSamplerCreateInfo info{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        info.magFilter = filter == Filter::Nearest ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
        info.minFilter = info.magFilter;
        info.mipmapMode = mipLevels > 1 ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
        const VkSamplerAddressMode addrMode =
            repeatAddress ? VK_SAMPLER_ADDRESS_MODE_REPEAT : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        info.addressModeU = info.addressModeV = info.addressModeW = addrMode;
        info.maxAnisotropy = 1.0f;
        info.minLod = 0.0f;
        info.maxLod = mipLevels > 1 ? static_cast<float>(mipLevels - 1) : 0.0f;
        Check(vkCreateSampler(m_device, &info, nullptr, &r.sampler), "vkCreateSampler");
      }
      VkDescriptorPool CreateDescriptorPoolChunk()
      {
        VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, kDescriptorPoolChunkSize};
        VkDescriptorPoolCreateInfo pool{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        pool.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
        pool.maxSets = kDescriptorPoolChunkSize;
        pool.poolSizeCount = 1;
        pool.pPoolSizes = &size;
        VkDescriptorPool created = VK_NULL_HANDLE;
        Check(vkCreateDescriptorPool(m_device, &pool, nullptr, &created), "vkCreateDescriptorPool");
        m_descriptorPools.push_back(created);
        return created;
      }
      void CreateDescriptor(TextureResource &r)
      {
        VkDescriptorSetAllocateInfo alloc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        alloc.descriptorSetCount = 1;
        alloc.pSetLayouts = &m_descriptorLayout;
        for (auto it = m_descriptorPools.rbegin(); it != m_descriptorPools.rend(); ++it)
        {
          alloc.descriptorPool = *it;
          const VkResult result = vkAllocateDescriptorSets(m_device, &alloc, &r.descriptor);
          if (result == VK_SUCCESS)
          {
            r.descriptorPool = *it;
            UpdateDescriptor(r);
            return;
          }
          if (result != VK_ERROR_OUT_OF_POOL_MEMORY && result != VK_ERROR_FRAGMENTED_POOL)
            Check(result, "vkAllocateDescriptorSets");
        }
        VkDescriptorPool freshPool = CreateDescriptorPoolChunk();
        alloc.descriptorPool = freshPool;
        Check(vkAllocateDescriptorSets(m_device, &alloc, &r.descriptor), "vkAllocateDescriptorSets");
        r.descriptorPool = freshPool;
        UpdateDescriptor(r);
      }
      void UpdateDescriptor(TextureResource &r)
      {
        VkDescriptorImageInfo image{};
        image.sampler = r.sampler;
        image.imageView = r.view;
        image.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        write.dstSet = r.descriptor;
        write.dstBinding = 0;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        write.pImageInfo = &image;
        vkUpdateDescriptorSets(m_device, 1, &write, 0, nullptr);
      }
      void DestroyTextureResource(TextureResource &r)
      {
        if (r.bindlessIndex != kInvalidBindlessIndex)
        {
          m_bindlessAllocator.Free(r.bindlessIndex);
          r.bindlessIndex = kInvalidBindlessIndex;
        }
        if (r.framebuffer)
          vkDestroyFramebuffer(m_device, r.framebuffer, nullptr);
        if (r.uiDescriptor && m_bImGuiInitialized)
          ImGui_ImplVulkan_RemoveTexture(r.uiDescriptor);
        if (r.descriptor && r.descriptorPool)
          vkFreeDescriptorSets(m_device, r.descriptorPool, 1, &r.descriptor);
        if (r.sampler)
          vkDestroySampler(m_device, r.sampler, nullptr);
        if (r.view)
          vkDestroyImageView(m_device, r.view, nullptr);
        if (r.image)
          vkDestroyImage(m_device, r.image, nullptr);
        FreeDeviceMemory(r.memory);
        r = {};
      }
      // Depth image (D32, Reverse-Z) owned as a TextureResource so it can use the deferred delete queue.
      TextureResource CreateDepthImageResource(int width, int height, bool bSampleable = false)
      {
        TextureResource r;
        r.width = width;
        r.height = height;
        r.format = kDepthFormat;
        VkImageCreateInfo image{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        image.imageType = VK_IMAGE_TYPE_2D;
        image.extent = {(uint32_t)width, (uint32_t)height, 1};
        image.mipLevels = 1;
        image.arrayLayers = 1;
        image.format = kDepthFormat;
        image.tiling = VK_IMAGE_TILING_OPTIMAL;
        image.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        image.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                      VK_IMAGE_USAGE_TRANSFER_DST_BIT | (bSampleable ? VK_IMAGE_USAGE_SAMPLED_BIT : 0u);
        image.samples = VK_SAMPLE_COUNT_1_BIT;
        image.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        try
        {
          Check(vkCreateImage(m_device, &image, nullptr, &r.image), "vkCreateImage viewport depth");
          VkMemoryRequirements req{};
          vkGetImageMemoryRequirements(m_device, r.image, &req);
          VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
          alloc.allocationSize = req.size;
          alloc.memoryTypeIndex = FindMemoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
          AllocateDeviceMemory(alloc, r.memory, "vkAllocateMemory viewport depth");
          Check(vkBindImageMemory(m_device, r.image, r.memory, 0), "vkBindImageMemory viewport depth");
          VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
          view.image = r.image;
          view.viewType = VK_IMAGE_VIEW_TYPE_2D;
          view.format = kDepthFormat;
          view.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
          view.subresourceRange.levelCount = 1;
          view.subresourceRange.layerCount = 1;
          Check(vkCreateImageView(m_device, &view, nullptr, &r.view), "vkCreateImageView viewport depth");
          return r;
        }
        catch (...)
        {
          DestroyTextureResource(r);
          throw;
        }
      }
      void CreateWhiteTexture()
      {
        ImageData pixel{1, 1, {255, 255, 255, 255}};
        m_whiteTexture = CreateTexture(pixel);
      }
      void CreateDefaultFontTexture()
      {
        m_fontTexture = CreateTexture(BuildDefaultFontAtlasImage());
        SetTextureFilter(m_fontTexture, Filter::Nearest);
      }
      std::vector<const char *> GetRequiredInstanceExtensions() const
      {
#ifdef _WIN32
        return {VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_WIN32_SURFACE_EXTENSION_NAME};
#elif defined(__ANDROID__)
        return {VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_ANDROID_SURFACE_EXTENSION_NAME};
#else
        throw std::runtime_error("Vulkan surface extensions are not configured for this platform yet");
#endif
      }
      void CreateInstance()
      {
        uint32_t uLoaderVersion = VK_API_VERSION_1_0;
        if (auto pEnumerateVersion = reinterpret_cast<PFN_vkEnumerateInstanceVersion>(
                vkGetInstanceProcAddr(nullptr, "vkEnumerateInstanceVersion")))
        {
          pEnumerateVersion(&uLoaderVersion);
        }
        m_instanceApiVersion = uLoaderVersion >= VK_API_VERSION_1_2   ? VK_API_VERSION_1_2
                               : uLoaderVersion >= VK_API_VERSION_1_1 ? VK_API_VERSION_1_1
                                                                      : VK_API_VERSION_1_0;
        VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
        app.pApplicationName = m_windowDesc.title;
        app.applicationVersion = VK_MAKE_VERSION(1, 0, 0);
        app.pEngineName = "EngineV4 Render";
        app.engineVersion = VK_MAKE_VERSION(1, 0, 0);
        app.apiVersion = m_instanceApiVersion;
        std::vector<const char *> extensions = GetRequiredInstanceExtensions();
        std::vector<const char *> layers;
        VkDebugUtilsMessengerCreateInfoEXT debugInfo{VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
#if defined(_DEBUG) || (defined(__ANDROID__) && !defined(NDEBUG))
        const char *validationLayer = "VK_LAYER_KHRONOS_validation";
        if (HasInstanceLayer(validationLayer) && HasInstanceExtension(VK_EXT_DEBUG_UTILS_EXTENSION_NAME))
        {
          layers.push_back(validationLayer);
          extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
          debugInfo.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT |
                                      VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
          debugInfo.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT |
                                  VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                                  VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
          debugInfo.pfnUserCallback = ReportValidationMessage;
#ifdef __ANDROID__
          __android_log_print(ANDROID_LOG_INFO, "EngineV4Vulkan",
                              "[Vulkan] Validation layer enabled for this Debug build.");
#else
          std::cerr << "[Vulkan] Validation layer enabled for this Debug build.\n";
#endif
        }
#endif
        VkInstanceCreateInfo info{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
        info.pApplicationInfo = &app;
        info.enabledLayerCount = (uint32_t)layers.size();
        info.ppEnabledLayerNames = layers.data();
        info.enabledExtensionCount = (uint32_t)extensions.size();
        info.ppEnabledExtensionNames = extensions.data();
#if defined(_DEBUG) || (defined(__ANDROID__) && !defined(NDEBUG))
        if (!layers.empty())
          info.pNext = &debugInfo;
#endif
        Check(vkCreateInstance(&info, nullptr, &m_instance), "vkCreateInstance");
#if defined(_DEBUG) || (defined(__ANDROID__) && !defined(NDEBUG))
        if (!layers.empty())
        {
          auto createDebugMessenger = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(
              vkGetInstanceProcAddr(m_instance, "vkCreateDebugUtilsMessengerEXT"));
          if (!createDebugMessenger)
            throw std::runtime_error("VK_EXT_debug_utils was reported but its entry point is unavailable");
          Check(createDebugMessenger(m_instance, &debugInfo, nullptr, &m_debugMessenger),
                "vkCreateDebugUtilsMessengerEXT");
        }
#endif
      }
      void CreateSurface()
      {
#ifdef _WIN32
        VkWin32SurfaceCreateInfoKHR info{VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR};
        info.hwnd = glfwGetWin32Window(m_window);
        info.hinstance = GetModuleHandleW(nullptr);
        Check(vkCreateWin32SurfaceKHR(m_instance, &info, nullptr, &m_surface), "vkCreateWin32SurfaceKHR");
#elif defined(__ANDROID__)
        if (!m_pAndroidWindow)
          throw std::runtime_error("Cannot create Android Vulkan surface without an ANativeWindow");
        VkAndroidSurfaceCreateInfoKHR info{VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR};
        info.window = m_pAndroidWindow;
        Check(vkCreateAndroidSurfaceKHR(m_instance, &info, nullptr, &m_surface), "vkCreateAndroidSurfaceKHR");
#else
        throw std::runtime_error("Vulkan surface creation is not implemented for this platform yet");
#endif
      }
      QueueFamilies FindQueues(VkPhysicalDevice device)
      {
        QueueFamilies q;
        uint32_t count = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(device, &count, nullptr);
        std::vector<VkQueueFamilyProperties> props(count);
        vkGetPhysicalDeviceQueueFamilyProperties(device, &count, props.data());
        for (uint32_t i = 0; i < count; ++i)
        {
          const bool hasGraphics = (props[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0;
          VkBool32 supported = VK_FALSE;
          Check(vkGetPhysicalDeviceSurfaceSupportKHR(device, i, m_surface, &supported),
                "vkGetPhysicalDeviceSurfaceSupportKHR");
          if (hasGraphics && supported)
            return {i, i};
          if (hasGraphics && q.graphics == UINT32_MAX)
            q.graphics = i;
          if (supported && q.present == UINT32_MAX)
            q.present = i;
        }
        return q;
      }
      bool SupportsSwapchainExtension(VkPhysicalDevice device) const
      {
        uint32_t extCount = 0;
        if (vkEnumerateDeviceExtensionProperties(device, nullptr, &extCount, nullptr) != VK_SUCCESS || extCount == 0)
          return false;
        std::vector<VkExtensionProperties> extensions(extCount);
        if (vkEnumerateDeviceExtensionProperties(device, nullptr, &extCount, extensions.data()) != VK_SUCCESS)
          return false;
        return std::any_of(extensions.begin(), extensions.end(), [](const VkExtensionProperties &ext)
        {
          return std::strcmp(ext.extensionName, VK_KHR_SWAPCHAIN_EXTENSION_NAME) == 0;
        });
      }
      void SelectPhysicalDevice()
      {
        uint32_t count = 0;
        Check(vkEnumeratePhysicalDevices(m_instance, &count, nullptr), "vkEnumeratePhysicalDevices");
        if (count == 0)
          throw std::runtime_error("No Vulkan physical devices found");
        std::vector<VkPhysicalDevice> devices(count);
        Check(vkEnumeratePhysicalDevices(m_instance, &count, devices.data()), "vkEnumeratePhysicalDevices list");
        int bestScore = -1;
        VkPhysicalDeviceProperties bestProps{};
        for (auto d : devices)
        {
          if (!SupportsSwapchainExtension(d))
            continue;
          QueueFamilies q = FindQueues(d);
          if (q.graphics == UINT32_MAX || q.present == UINT32_MAX)
            continue;
          uint32_t formatCount = 0, presentModeCount = 0;
          if (vkGetPhysicalDeviceSurfaceFormatsKHR(d, m_surface, &formatCount, nullptr) != VK_SUCCESS ||
              formatCount == 0)
            continue;
          if (vkGetPhysicalDeviceSurfacePresentModesKHR(d, m_surface, &presentModeCount, nullptr) != VK_SUCCESS ||
              presentModeCount == 0)
            continue;
          VkPhysicalDeviceProperties props{};
          vkGetPhysicalDeviceProperties(d, &props);
          int score = 100;
          if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU)
            score = 1000;
          else if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU)
            score = 500;
          else if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU)
            score = 200;
          if (q.graphics == q.present)
            score += 50;
          if (score > bestScore)
          {
            bestScore = score;
            m_physical = d;
            m_families = q;
            bestProps = props;
          }
        }
        if (!m_physical)
          throw std::runtime_error("No Vulkan device supports graphics, presentation, and swapchain");
        m_maxMemoryAllocations = bestProps.limits.maxMemoryAllocationCount;
        m_deviceApiVersion = bestProps.apiVersion;
      }
      void CreateLogicalDevice()
      {
        float priority = 1.0f;
        std::set<uint32_t> unique{m_families.graphics, m_families.present};
        std::vector<VkDeviceQueueCreateInfo> queues;
        for (uint32_t family : unique)
        {
          VkDeviceQueueCreateInfo q{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
          q.queueFamilyIndex = family;
          q.queueCount = 1;
          q.pQueuePriorities = &priority;
          queues.push_back(q);
        }
        const uint32_t uEffectiveApiVersion = std::min(m_instanceApiVersion, m_deviceApiVersion);
        std::vector<const char *> ext = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
        // 3D RHI (F0-03): negative viewport height (Y flip) is core in Vulkan 1.1+ and via VK_KHR_maintenance1 on 1.0.
        if (uEffectiveApiVersion >= VK_API_VERSION_1_1)
        {
          m_negativeViewport = true;
        }
        else
        {
          m_negativeViewport = SupportsDeviceExtension(m_physical, VK_KHR_MAINTENANCE1_EXTENSION_NAME);
          if (m_negativeViewport)
            ext.push_back(VK_KHR_MAINTENANCE1_EXTENSION_NAME);
        }
        VkPhysicalDeviceFeatures supported{};
        vkGetPhysicalDeviceFeatures(m_physical, &supported);
        m_wireframeSupported = supported.fillModeNonSolid == VK_TRUE;
        m_supportsBC = supported.textureCompressionBC == VK_TRUE;
        m_supportsAstcLdr = supported.textureCompressionASTC_LDR == VK_TRUE;
        VkPhysicalDeviceFeatures features{};
        features.fillModeNonSolid = supported.fillModeNonSolid;
        features.textureCompressionBC = supported.textureCompressionBC;
        features.textureCompressionASTC_LDR = supported.textureCompressionASTC_LDR;

        // Bindless textures (F0-04): Vulkan 1.2 Descriptor Indexing.
        m_bindlessSupported = false;
        m_bindlessCapacity = 0;
        VkPhysicalDeviceDescriptorIndexingFeatures oEnabledIndexing{
            VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_FEATURES};
        if (uEffectiveApiVersion >= VK_API_VERSION_1_2)
        {
          VkPhysicalDeviceDescriptorIndexingFeatures oSupportedIndexing{
              VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_FEATURES};
          VkPhysicalDeviceFeatures2 oFeatures2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
          oFeatures2.pNext = &oSupportedIndexing;
          vkGetPhysicalDeviceFeatures2(m_physical, &oFeatures2);

          VkPhysicalDeviceDescriptorIndexingProperties oIndexingProps{
              VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_PROPERTIES};
          VkPhysicalDeviceProperties2 oProps2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
          oProps2.pNext = &oIndexingProps;
          vkGetPhysicalDeviceProperties2(m_physical, &oProps2);

          const bool bHasFeatures = oSupportedIndexing.shaderSampledImageArrayNonUniformIndexing == VK_TRUE &&
                                    oSupportedIndexing.descriptorBindingPartiallyBound == VK_TRUE &&
                                    oSupportedIndexing.descriptorBindingSampledImageUpdateAfterBind == VK_TRUE &&
                                    oSupportedIndexing.runtimeDescriptorArray == VK_TRUE;
          const uint32_t uMaxSlots =
              std::min({kMaxBindlessTextures, oIndexingProps.maxDescriptorSetUpdateAfterBindSampledImages,
                        oIndexingProps.maxDescriptorSetUpdateAfterBindSamplers,
                        oIndexingProps.maxPerStageDescriptorUpdateAfterBindSampledImages,
                        oIndexingProps.maxPerStageDescriptorUpdateAfterBindSamplers});
          if (bHasFeatures && uMaxSlots > 0)
          {
            m_bindlessSupported = true;
            m_bindlessCapacity = uMaxSlots;
            oEnabledIndexing.shaderSampledImageArrayNonUniformIndexing = VK_TRUE;
            oEnabledIndexing.descriptorBindingPartiallyBound = VK_TRUE;
            oEnabledIndexing.descriptorBindingSampledImageUpdateAfterBind = VK_TRUE;
            oEnabledIndexing.runtimeDescriptorArray = VK_TRUE;
          }
        }

        VkDeviceCreateInfo info{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
        if (m_bindlessSupported)
          info.pNext = &oEnabledIndexing;
        info.queueCreateInfoCount = (uint32_t)queues.size();
        info.pQueueCreateInfos = queues.data();
        info.pEnabledFeatures = &features;
        info.enabledExtensionCount = (uint32_t)ext.size();
        info.ppEnabledExtensionNames = ext.data();
        Check(vkCreateDevice(m_physical, &info, nullptr, &m_device), "vkCreateDevice");
        vkGetDeviceQueue(m_device, m_families.graphics, 0, &m_graphicsQueue);
        vkGetDeviceQueue(m_device, m_families.present, 0, &m_presentQueue);
      }
      void CreateSwapchain()
      {
        VkSurfaceCapabilitiesKHR caps{};
        Check(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(m_physical, m_surface, &caps),
              "vkGetPhysicalDeviceSurfaceCapabilitiesKHR");
        uint32_t presentModeCount = 0;
        Check(vkGetPhysicalDeviceSurfacePresentModesKHR(m_physical, m_surface, &presentModeCount, nullptr),
              "vkGetPhysicalDeviceSurfacePresentModesKHR count");
        std::vector<VkPresentModeKHR> presentModes(presentModeCount);
        Check(vkGetPhysicalDeviceSurfacePresentModesKHR(m_physical, m_surface, &presentModeCount,
                                                        presentModes.data()),
              "vkGetPhysicalDeviceSurfacePresentModesKHR list");
        const VkPresentModeKHR presentMode = !m_windowDesc.vsync &&
                                                    std::find(presentModes.begin(), presentModes.end(),
                                                              VK_PRESENT_MODE_IMMEDIATE_KHR) != presentModes.end()
                                                ? VK_PRESENT_MODE_IMMEDIATE_KHR
                                                : VK_PRESENT_MODE_FIFO_KHR;
        uint32_t count = 0;
        Check(vkGetPhysicalDeviceSurfaceFormatsKHR(m_physical, m_surface, &count, nullptr),
              "vkGetPhysicalDeviceSurfaceFormatsKHR count");
        std::vector<VkSurfaceFormatKHR> formats(count);
        Check(vkGetPhysicalDeviceSurfaceFormatsKHR(m_physical, m_surface, &count, formats.data()),
              "vkGetPhysicalDeviceSurfaceFormatsKHR list");
        if (formats.empty())
          throw std::runtime_error("Surface has no supported format");
        VkSurfaceFormatKHR chosen = formats[0];
        for (auto f : formats)
          if (f.format == VK_FORMAT_B8G8R8A8_UNORM || f.format == VK_FORMAT_R8G8B8A8_UNORM)
          {
            chosen = f;
            break;
          }
        m_format = chosen.format;
        if (caps.currentExtent.width != UINT32_MAX)
          m_extent = caps.currentExtent;
        else
        {
          int w = 0, h = 0;
#ifdef _WIN32
          glfwGetFramebufferSize(m_window, &w, &h);
#elif defined(__ANDROID__)
          if (m_pAndroidWindow)
          {
            w = ANativeWindow_getWidth(m_pAndroidWindow);
            h = ANativeWindow_getHeight(m_pAndroidWindow);
          }
#endif
          m_extent.width = (uint32_t)std::clamp(w, (int)caps.minImageExtent.width, (int)caps.maxImageExtent.width);
          m_extent.height = (uint32_t)std::clamp(h, (int)caps.minImageExtent.height, (int)caps.maxImageExtent.height);
        }
        uint32_t images = caps.minImageCount + 1;
        if (caps.maxImageCount && images > caps.maxImageCount)
          images = caps.maxImageCount;
        VkSwapchainCreateInfoKHR info{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
        info.surface = m_surface;
        info.minImageCount = images;
        info.imageFormat = chosen.format;
        info.imageColorSpace = chosen.colorSpace;
        info.imageExtent = m_extent;
        info.imageArrayLayers = 1;
        info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        info.preTransform = caps.currentTransform;
        VkCompositeAlphaFlagBitsKHR compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
        const VkCompositeAlphaFlagBitsKHR preferredAlpha[] = {
            VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR, VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR,
            VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR, VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR};
        for (VkCompositeAlphaFlagBitsKHR candidate : preferredAlpha)
        {
          if (caps.supportedCompositeAlpha & candidate)
          {
            compositeAlpha = candidate;
            break;
          }
        }
        info.compositeAlpha = compositeAlpha;
        info.presentMode = presentMode;
        info.clipped = VK_TRUE;
        uint32_t familyIds[] = {m_families.graphics, m_families.present};
        if (familyIds[0] != familyIds[1])
        {
          info.imageSharingMode = VK_SHARING_MODE_CONCURRENT;
          info.queueFamilyIndexCount = 2;
          info.pQueueFamilyIndices = familyIds;
        }
        else
          info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
        Check(vkCreateSwapchainKHR(m_device, &info, nullptr, &m_swapchain), "vkCreateSwapchainKHR");
        Check(vkGetSwapchainImagesKHR(m_device, m_swapchain, &images, nullptr), "vkGetSwapchainImagesKHR count");
        m_images.resize(images);
        Check(vkGetSwapchainImagesKHR(m_device, m_swapchain, &images, m_images.data()), "vkGetSwapchainImagesKHR list");
        m_renderFinished.resize(images, VK_NULL_HANDLE);
        VkSemaphoreCreateInfo semaphore{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        for (VkSemaphore &renderFinished : m_renderFinished)
          Check(vkCreateSemaphore(m_device, &semaphore, nullptr, &renderFinished), "vkCreateSemaphore present");
      }
      void CreateImageViews()
      {
        m_imageViews.resize(m_images.size());
        for (size_t i = 0; i < m_images.size(); ++i)
        {
          VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
          view.image = m_images[i];
          view.viewType = VK_IMAGE_VIEW_TYPE_2D;
          view.format = m_format;
          view.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
          view.subresourceRange.levelCount = 1;
          view.subresourceRange.layerCount = 1;
          Check(vkCreateImageView(m_device, &view, nullptr, &m_imageViews[i]), "vkCreateImageView swapchain");
        }
      }
      VkRenderPass CreateRenderPass(VkFormat format, VkImageLayout finalLayout,
                                    VkImageLayout initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
                                    VkAttachmentLoadOp loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR)
      {
        VkAttachmentDescription color{};
        color.format = format;
        color.samples = VK_SAMPLE_COUNT_1_BIT;
        color.loadOp = loadOp;
        color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        color.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        color.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        color.initialLayout = initialLayout;
        color.finalLayout = finalLayout;
        VkAttachmentReference ref{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        VkSubpassDescription sub{};
        sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        sub.colorAttachmentCount = 1;
        sub.pColorAttachments = &ref;
        VkSubpassDependency aDependencies[2]{};
        aDependencies[0].srcSubpass = VK_SUBPASS_EXTERNAL;
        aDependencies[0].dstSubpass = 0;
        aDependencies[0].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                                        VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
        aDependencies[0].dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        aDependencies[0].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_SHADER_READ_BIT;
        aDependencies[0].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        aDependencies[1].srcSubpass = 0;
        aDependencies[1].dstSubpass = VK_SUBPASS_EXTERNAL;
        aDependencies[1].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        aDependencies[1].dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
        aDependencies[1].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        aDependencies[1].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        VkRenderPassCreateInfo info{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
        info.attachmentCount = 1;
        info.pAttachments = &color;
        info.subpassCount = 1;
        info.pSubpasses = &sub;
        info.dependencyCount = 2;
        info.pDependencies = aDependencies;
        VkRenderPass pass;
        Check(vkCreateRenderPass(m_device, &info, nullptr, &pass), "vkCreateRenderPass");
        return pass;
      }
      void CreateRenderPasses()
      {
        m_screenRenderPass = CreateRenderPass(m_format, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
        m_targetRenderPass = CreateRenderPass(VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
      }
      void CreateDescriptors()
      {
        VkDescriptorSetLayoutBinding binding{};
        binding.binding = 0;
        binding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        binding.descriptorCount = 1;
        binding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
        VkDescriptorSetLayoutCreateInfo layout{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        layout.bindingCount = 1;
        layout.pBindings = &binding;
        Check(vkCreateDescriptorSetLayout(m_device, &layout, nullptr, &m_descriptorLayout),
              "vkCreateDescriptorSetLayout");
        CreateDescriptorPoolChunk();
      }
      VkShaderModule CreateShaderModule(const std::string &path)
      {
        const std::vector<uint8_t> code = ReadFile(path);
        if (code.size() < sizeof(uint32_t) * 5 || code.size() % sizeof(uint32_t) != 0)
          throw std::runtime_error("Invalid SPIR-V size in shader file: " + path);
        std::vector<uint32_t> words(code.size() / sizeof(uint32_t));
        std::memcpy(words.data(), code.data(), code.size());
        if (words[0] != 0x07230203u)
          throw std::runtime_error("Invalid SPIR-V magic number in shader file: " + path);
        VkShaderModuleCreateInfo info{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        info.codeSize = words.size() * sizeof(uint32_t);
        info.pCode = words.data();
        VkShaderModule module = VK_NULL_HANDLE;
        Check(vkCreateShaderModule(m_device, &info, nullptr, &module), "vkCreateShaderModule");
        return module;
      }
      VkPipeline CreateGraphicsPipeline(const std::string &vsPath, const std::string &fsPath, VkRenderPass pass,
                                        VkPipelineLayout layout, bool vertexInput, BlendMode blendMode)
      {
        VkShaderModule vs = CreateShaderModule(vsPath), fs = VK_NULL_HANDLE;
        try
        {
          fs = CreateShaderModule(fsPath);
        }
        catch (...)
        {
          vkDestroyShaderModule(m_device, vs, nullptr);
          throw;
        }
        VkPipelineShaderStageCreateInfo stages[2]{};
        stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
        stages[0].module = vs;
        stages[0].pName = "main";
        stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
        stages[1].module = fs;
        stages[1].pName = "main";
        VkVertexInputBindingDescription binding{0, sizeof(Vertex), VK_VERTEX_INPUT_RATE_VERTEX};
        VkVertexInputAttributeDescription attrs[] = {{0, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(Vertex, x)},
                                                     {1, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(Vertex, u)},
                                                     {2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(Vertex, r)}};
        VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        if (vertexInput)
        {
          vi.vertexBindingDescriptionCount = 1;
          vi.pVertexBindingDescriptions = &binding;
          vi.vertexAttributeDescriptionCount = 3;
          vi.pVertexAttributeDescriptions = attrs;
        }
        VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        vp.viewportCount = 1;
        vp.scissorCount = 1;
        VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        rs.polygonMode = VK_POLYGON_MODE_FILL;
        rs.lineWidth = 1.0f;
        rs.cullMode = VK_CULL_MODE_NONE;
        rs.frontFace = VK_FRONT_FACE_CLOCKWISE;
        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        VkPipelineColorBlendAttachmentState blend{};
        blend.colorWriteMask = 0xf;
        if (blendMode != BlendMode::Opaque)
        {
          blend.blendEnable = VK_TRUE;
          blend.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
          blend.dstColorBlendFactor =
              blendMode == BlendMode::Additive ? VK_BLEND_FACTOR_ONE : VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
          blend.colorBlendOp = VK_BLEND_OP_ADD;
          blend.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
          blend.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
          blend.alphaBlendOp = VK_BLEND_OP_ADD;
        }
        VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        cb.attachmentCount = 1;
        cb.pAttachments = &blend;
        VkDynamicState dyns[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dyn{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        dyn.dynamicStateCount = 2;
        dyn.pDynamicStates = dyns;
        VkGraphicsPipelineCreateInfo info{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        info.stageCount = 2;
        info.pStages = stages;
        info.pVertexInputState = &vi;
        info.pInputAssemblyState = &ia;
        info.pViewportState = &vp;
        info.pRasterizationState = &rs;
        info.pMultisampleState = &ms;
        info.pColorBlendState = &cb;
        info.pDynamicState = &dyn;
        info.layout = layout;
        info.renderPass = pass;
        VkPipeline pipeline = VK_NULL_HANDLE;
        VkResult result = vkCreateGraphicsPipelines(m_device, VK_NULL_HANDLE, 1, &info, nullptr, &pipeline);
        vkDestroyShaderModule(m_device, vs, nullptr);
        vkDestroyShaderModule(m_device, fs, nullptr);
        Check(result, "vkCreateGraphicsPipelines");
        return pipeline;
      }
      void CreatePipelineLayouts()
      {
        VkPushConstantRange range{};
        range.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
        range.size = sizeof(PushData);
        VkPipelineLayoutCreateInfo layout{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        layout.setLayoutCount = 1;
        layout.pSetLayouts = &m_descriptorLayout;
        layout.pushConstantRangeCount = 1;
        layout.pPushConstantRanges = &range;
        Check(vkCreatePipelineLayout(m_device, &layout, nullptr, &m_pipelineLayout), "vkCreatePipelineLayout 2d");
        VkPipelineLayoutCreateInfo triangle{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        Check(vkCreatePipelineLayout(m_device, &triangle, nullptr, &m_triangleLayout),
              "vkCreatePipelineLayout triangle");
      }
      void CreateScreenPipelines()
      {
        for (int i = 0; i < 3; ++i)
          m_pipelines[i] = CreateGraphicsPipeline("shaders/sprite.vert.spv", "shaders/sprite.frag.spv",
                                                  m_screenRenderPass, m_pipelineLayout, true, (BlendMode)i);
        m_trianglePipeline = CreateGraphicsPipeline("shaders/triangle.vert.spv", "shaders/triangle.frag.spv",
                                                    m_screenRenderPass, m_triangleLayout, false, BlendMode::Opaque);
      }
      void CreateTargetPipelines()
      {
        for (int i = 0; i < 3; ++i)
          m_targetPipelines[i] = CreateGraphicsPipeline("shaders/sprite.vert.spv", "shaders/sprite.frag.spv",
                                                        m_targetRenderPass, m_pipelineLayout, true, (BlendMode)i);
      }
      void CreateFramebuffers()
      {
        m_framebuffers.resize(m_imageViews.size());
        for (size_t i = 0; i < m_imageViews.size(); ++i)
        {
          VkFramebufferCreateInfo fb{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
          fb.renderPass = m_screenRenderPass;
          fb.attachmentCount = 1;
          fb.pAttachments = &m_imageViews[i];
          fb.width = m_extent.width;
          fb.height = m_extent.height;
          fb.layers = 1;
          Check(vkCreateFramebuffer(m_device, &fb, nullptr, &m_framebuffers[i]), "vkCreateFramebuffer");
        }
      }
      void CreateCommands()
      {
        VkCommandPoolCreateInfo pool{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        pool.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        pool.queueFamilyIndex = m_families.graphics;
        Check(vkCreateCommandPool(m_device, &pool, nullptr, &m_commandPool), "vkCreateCommandPool");
        VkCommandBufferAllocateInfo alloc{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        alloc.commandPool = m_commandPool;
        alloc.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        alloc.commandBufferCount = kFrames;
        Check(vkAllocateCommandBuffers(m_device, &alloc, m_commands), "vkAllocateCommandBuffers");
        alloc.commandBufferCount = 1;
        Check(vkAllocateCommandBuffers(m_device, &alloc, &m_renderTargetCommand),
              "vkAllocateCommandBuffers render target");
      }
      void CreateVertexBuffers()
      {
        for (uint32_t i = 0; i < kFrames; ++i)
        {
          CreateBuffer(kVertexBufferBytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                       VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, m_vertexBuffers[i],
                       m_vertexMemory[i]);
          Check(vkMapMemory(m_device, m_vertexMemory[i], 0, kVertexBufferBytes, 0, &m_vertexMapped[i]),
                "vkMapMemory vertex buffer");
        }
        CreateBuffer(kVertexBufferBytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                     VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                     m_renderTargetVertexBuffer, m_renderTargetVertexMemory);
        Check(vkMapMemory(m_device, m_renderTargetVertexMemory, 0, kVertexBufferBytes, 0, &m_renderTargetVertexMapped),
              "vkMapMemory render target vertex buffer");
      }
      void CreateSync()
      {
        VkSemaphoreCreateInfo sem{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        VkFenceCreateInfo fence{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        fence.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        for (uint32_t i = 0; i < kFrames; ++i)
        {
          Check(vkCreateSemaphore(m_device, &sem, nullptr, &m_imageAvailable[i]), "vkCreateSemaphore");
          Check(vkCreateFence(m_device, &fence, nullptr, &m_fences[i]), "vkCreateFence");
        }
        Check(vkCreateFence(m_device, &fence, nullptr, &m_renderTargetFence), "vkCreateFence render target");
      }
      void BeginPass(VkRenderPass pass, VkFramebuffer framebuffer, Color clear)
      {
        VkClearValue value{};
        value.color = {clear.r / 255.0f, clear.g / 255.0f, clear.b / 255.0f, clear.a / 255.0f};
        VkRenderPassBeginInfo info{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        info.renderPass = pass;
        info.framebuffer = framebuffer;
        info.renderArea.extent = m_targetExtent;
        info.clearValueCount = 1;
        info.pClearValues = &value;
        vkCmdBeginRenderPass(m_activeCommand, &info, VK_SUBPASS_CONTENTS_INLINE);
      }
      void GetLogicalExtent(float &outWidth, float &outHeight) const
      {
        outWidth = (float)m_targetExtent.width;
        outHeight = (float)m_targetExtent.height;
#ifdef _WIN32
        if (!m_renderTargetRecording && m_window)
        {
          int windowWidth = 0, windowHeight = 0;
          glfwGetWindowSize(m_window, &windowWidth, &windowHeight);
          if (windowWidth > 0 && windowHeight > 0)
          {
            outWidth = (float)windowWidth;
            outHeight = (float)windowHeight;
          }
        }
#endif
      }
      void SetViewportAndScissor()
      {
        // The target extent is in framebuffer pixels; logical scissor rects scale to framebuffer pixels on HiDPI.
        VkViewport vp{0, 0, (float)m_targetExtent.width, (float)m_targetExtent.height, 0, 1};
        vkCmdSetViewport(m_activeCommand, 0, 1, &vp);
        Rect r = m_scissors.empty() ? Rect{0, 0, (float)m_targetExtent.width, (float)m_targetExtent.height}
                                    : m_scissors.back();
        if (!m_scissors.empty())
        {
          float logicalWidth = 0.0f, logicalHeight = 0.0f;
          GetLogicalExtent(logicalWidth, logicalHeight);
          if (logicalWidth > 0.0f && logicalHeight > 0.0f)
          {
            const float scaleX = (float)m_targetExtent.width / logicalWidth;
            const float scaleY = (float)m_targetExtent.height / logicalHeight;
            r.x *= scaleX;
            r.y *= scaleY;
            r.width *= scaleX;
            r.height *= scaleY;
          }
        }
        const float rightEdge = r.x + r.width;
        const float bottomEdge = r.y + r.height;
        if (!std::isfinite(r.x) || !std::isfinite(r.y) || !std::isfinite(rightEdge) ||
            !std::isfinite(bottomEdge))
          r = {0, 0, 0, 0};
        const float maxX = std::min((float)m_targetExtent.width, (float)INT32_MAX);
        const float maxY = std::min((float)m_targetExtent.height, (float)INT32_MAX);
        const float left = std::clamp(r.x, 0.0f, maxX);
        const float top = std::clamp(r.y, 0.0f, maxY);
        const float clippedRight = std::clamp(r.x + r.width, left, maxX);
        const float clippedBottom = std::clamp(r.y + r.height, top, maxY);
        int32_t x = (int32_t)std::floor(left);
        int32_t y = (int32_t)std::floor(top);
        int32_t right = (int32_t)std::ceil(clippedRight);
        int32_t bottom = (int32_t)std::ceil(clippedBottom);
        VkRect2D scissor{{x, y}, {(uint32_t)(right - x), (uint32_t)(bottom - y)}};
        vkCmdSetScissor(m_activeCommand, 0, 1, &scissor);
      }
      void BindAndDraw(uint64_t textureId, const float *uniforms)
      {
        auto ti = m_textures.find(textureId);
        if (ti == m_textures.end())
          ti = m_textures.find(m_whiteTexture.id);
        if (ti == m_textures.end())
          return;
        VkPipeline pipeline = m_renderTargetRecording ? m_targetPipelines[(int)m_blendMode]
                                                       : m_pipelines[(int)m_blendMode];
        VkPipelineLayout layout = m_pipelineLayout;
        auto si = m_shaders.find(m_activeShader);
        if (m_activeShader && si != m_shaders.end() && si->second.pipelines[0])
        {
          pipeline = m_renderTargetRecording ? si->second.targetPipelines[(int)m_blendMode]
                                             : si->second.pipelines[(int)m_blendMode];
          uniforms = si->second.uniforms.data();
        }
        vkCmdBindPipeline(m_activeCommand, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
        VkDescriptorSet descriptor = ti->second.descriptor;
        vkCmdBindDescriptorSets(m_activeCommand, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1, &descriptor, 0,
                                nullptr);
        PushData push{};
        GetLogicalExtent(push.width, push.height);
        push.renderTargetFlip = m_targetFlip ? 1.0f : 0.0f;
        push.time = (float)GetTime();
        if (uniforms)
          std::memcpy(push.user, uniforms, sizeof(push.user));
        vkCmdPushConstants(m_activeCommand, layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                           sizeof(push), &push);
        VkDeviceSize offset = m_bufferOffset;
        VkBuffer oVertexBuffer = m_renderTargetRecording ? m_renderTargetVertexBuffer : m_vertexBuffers[m_frame];
        vkCmdBindVertexBuffers(m_activeCommand, 0, 1, &oVertexBuffer, &offset);
        SetViewportAndScissor();
        vkCmdDraw(m_activeCommand, (uint32_t)m_vertexCount, 1, 0, 0);
      }
      void Flush()
      {
        if (!m_recording || m_scene3DActive || m_vertices.empty())
          return;
        if (m_vertexCount != m_vertices.size())
          m_vertexCount = m_vertices.size();
        // Upload all compatible queued vertices contiguously, then issue one draw for the whole batch.
        const size_t size = m_vertices.size() * sizeof(Vertex);
        if (m_bufferOffset > kVertexBufferBytes || size > kVertexBufferBytes - m_bufferOffset)
        {
          std::cerr << "[Vulkan] 2D batch exceeded per-frame vertex buffer capacity; dropping overflow batch\n";
          m_vertices.clear();
          m_vertexCount = 0;
          return;
        }
        const uint32_t buffer = m_frame;
        void *pVertexData = m_renderTargetRecording ? m_renderTargetVertexMapped : m_vertexMapped[buffer];
        std::memcpy((char *)pVertexData + m_bufferOffset, m_vertices.data(), (size_t)size);
        auto si = m_shaders.find(m_activeShader);
        BindAndDraw(m_batchTexture, si == m_shaders.end() ? nullptr : si->second.uniforms.data());
        m_bufferOffset += (size_t)size;
        m_vertices.clear();
        m_vertexCount = 0;
      }
      void FlushIfTexture(uint64_t texture)
      {
        if (m_batchTexture == texture)
          Flush();
      }
      void AddTriangle(uint64_t texture, Vec2 a, Vec2 b, Vec2 c, Color color)
      {
        if (!m_recording)
          return;
        if (m_renderTargetRecording && texture == m_activeRenderTarget)
        {
          std::cerr << "[Vulkan] Render target cannot be sampled while it is being rendered\n";
          return;
        }
        if (m_batchTexture != texture)
        {
          Flush();
          m_batchTexture = texture;
        }
        if (m_vertices.size() + 3 > kMaxBatchVertices)
          Flush();
        const float r = color.r / 255.0f, g = color.g / 255.0f, bcol = color.b / 255.0f, alpha = color.a / 255.0f;
        m_vertices.push_back({a.x, a.y, 0, 0, r, g, bcol, alpha});
        m_vertices.push_back({b.x, b.y, 0, 0, r, g, bcol, alpha});
        m_vertices.push_back({c.x, c.y, 0, 0, r, g, bcol, alpha});
        m_vertexCount += 3;
      }
      void AddQuad(uint64_t texture, Vec2 a, Vec2 b, Vec2 c, Vec2 d, Color tint, float u0 = 0, float v0 = 0,
                   float u1 = 1, float v1 = 1)
      {
        if (!m_recording)
          return;
        if (m_renderTargetRecording && texture == m_activeRenderTarget)
        {
          std::cerr << "[Vulkan] Render target cannot be sampled while it is being rendered\n";
          return;
        }
        if (m_batchTexture != texture)
        {
          Flush();
          m_batchTexture = texture;
        }
        if (m_vertices.size() + 6 > kMaxBatchVertices)
          Flush();
        const float r = tint.r / 255.0f, g = tint.g / 255.0f, blue = tint.b / 255.0f, alpha = tint.a / 255.0f;
        Vertex va{a.x, a.y, u0, v0, r, g, blue, alpha}, vb{b.x, b.y, u1, v0, r, g, blue, alpha};
        Vertex vc{c.x, c.y, u1, v1, r, g, blue, alpha}, vd{d.x, d.y, u0, v1, r, g, blue, alpha};
        m_vertices.insert(m_vertices.end(), {va, vb, vc, va, vc, vd});
        m_vertexCount += 6;
      }
      std::array<Vec2, 36> RoundedOutline(Rect r, float radius)
      {
        std::array<Vec2, 36> points{};
        const Vec2 centers[] = {{r.x + r.width - radius, r.y + radius},
                                {r.x + r.width - radius, r.y + r.height - radius},
                                {r.x + radius, r.y + r.height - radius},
                                {r.x + radius, r.y + radius}};
        const float starts[] = {-90, 0, 90, 180};
        size_t index = 0;
        for (int corner = 0; corner < 4; ++corner)
          for (int step = 0; step <= 8; ++step)
          {
            float angle = (starts[corner] + step * 90.0f / 8.0f) * 0.017453292519943295f;
            points[index++] = {centers[corner].x + std::cos(angle) * radius,
                               centers[corner].y + std::sin(angle) * radius};
          }
        return points;
      }
      size_t UniformSlot(const char *name) const
      {
        if (name)
        {
          for (size_t i = 0; i < 7; ++i)
          {
            std::string s = "user" + std::to_string(i);
            if (s == name)
              return i * 4;
            s = "userData[" + std::to_string(i) + "]";
            if (s == name)
              return i * 4;
          }
          uint32_t hash = 2166136261u;
          for (const unsigned char *p = (const unsigned char *)name; *p; ++p)
            hash = (hash ^ *p) * 16777619u;
          return (hash % 7) * 4;
        }
        return 0;
      }
      void DestroyShaderResource(ShaderResource &r)
      {
        for (auto p : r.pipelines)
          if (p)
            vkDestroyPipeline(m_device, p, nullptr);
        for (auto p : r.targetPipelines)
          if (p)
            vkDestroyPipeline(m_device, p, nullptr);
        r = {};
      }
      void EnqueueDeferredDelete(DeferredDelete &&entry)
      {
        const uint64_t retireScreen =
            (m_recording && !m_renderTargetRecording) ? m_screenSubmitSerial + 1 : m_screenSubmitSerial;
        const uint64_t retireRt = m_renderTargetRecording ? m_rtSubmitSerial + 1 : m_rtSubmitSerial;
        if (retireScreen <= m_completedScreenSerial && retireRt <= m_completedRtSerial)
        {
          DestroyDeferred(entry);
          return;
        }
        entry.screenSerial = retireScreen;
        entry.rtSerial = retireRt;
        m_deferredDeletes.push_back(std::move(entry));
      }
      void CollectDeferredDeletes()
      {
        if (m_deferredDeletes.empty() || !m_device)
          return;
        if (m_renderTargetSubmitted && m_renderTargetFence &&
            vkGetFenceStatus(m_device, m_renderTargetFence) == VK_SUCCESS)
        {
          m_renderTargetSubmitted = false;
          m_completedRtSerial = m_rtSubmitSerial;
        }
        while (!m_deferredDeletes.empty())
        {
          DeferredDelete &front = m_deferredDeletes.front();
          if (front.screenSerial > m_completedScreenSerial || front.rtSerial > m_completedRtSerial)
            break;
          DestroyDeferred(front);
          m_deferredDeletes.pop_front();
        }
      }
      void FlushAllDeferredDeletes()
      {
        for (DeferredDelete &entry : m_deferredDeletes)
          DestroyDeferred(entry);
        m_deferredDeletes.clear();
      }
#ifdef __ANDROID__
      static void OnAndroidAppCmd(::android_app *pApp, int32_t iCmd)
      {
        auto *pSelf = static_cast<CVulkanDevice *>(pApp ? pApp->userData : nullptr);
        if (!pSelf)
          return;
        switch (iCmd)
        {
        case APP_CMD_INIT_WINDOW:
          pSelf->m_pAndroidWindow = pApp->window;
          pSelf->UpdateAndroidSafeAreaInsets();
          pSelf->ResetFrameClock();
          if (pSelf->m_ready && pSelf->m_pAndroidWindow)
            pSelf->m_bAndroidSurfaceDirty = true;
          break;
        case APP_CMD_TERM_WINDOW:
          pSelf->m_pAndroidWindow = nullptr;
          pSelf->m_bAndroidSurfaceDirty = true;
          pSelf->ApplyAndroidTouchEvent(-1, {}, TouchPhase::Cancelled);
          if (pSelf->m_ready && !pSelf->m_recording)
            pSelf->DestroySwapchainAndSurface();
          break;
        case APP_CMD_PAUSE:
          pSelf->ApplyAndroidTouchEvent(-1, {}, TouchPhase::Cancelled);
          break;
        case APP_CMD_WINDOW_RESIZED:
        case APP_CMD_CONTENT_RECT_CHANGED:
          pSelf->UpdateAndroidSafeAreaInsets();
          pSelf->m_bAndroidSwapchainDirty = true;
          break;
        case APP_CMD_RESUME:
        case APP_CMD_GAINED_FOCUS:
          pSelf->ResetFrameClock();
          break;
        case APP_CMD_DESTROY:
          pSelf->m_bAndroidDestroyRequested = true;
          break;
        default:
          break;
        }
      }

      void UpdateAndroidSafeAreaInsets()
      {
        m_oAndroidSafeInsets = {};
        if (!m_pAndroidApp || !m_pAndroidWindow)
          return;
        const int iWidth = ANativeWindow_getWidth(m_pAndroidWindow);
        const int iHeight = ANativeWindow_getHeight(m_pAndroidWindow);
        const ARect &oRect = m_pAndroidApp->contentRect;
        if (iWidth <= 0 || iHeight <= 0 || oRect.right <= oRect.left || oRect.bottom <= oRect.top)
          return;
        m_oAndroidSafeInsets.left = (float)std::clamp(oRect.left, 0, iWidth);
        m_oAndroidSafeInsets.top = (float)std::clamp(oRect.top, 0, iHeight);
        m_oAndroidSafeInsets.right = (float)std::clamp(iWidth - oRect.right, 0, iWidth);
        m_oAndroidSafeInsets.bottom = (float)std::clamp(iHeight - oRect.bottom, 0, iHeight);
      }

      void BeginAndroidTouchFrame()
      {
        for (TouchPoint &oTouch : m_aoAndroidTouches)
        {
          oTouch.pressed = false;
          if (oTouch.released)
            oTouch = {};
        }
      }

      void ApplyAndroidTouchEvent(std::int64_t iId, Vec2 v2Position, TouchPhase ePhase)
      {
        if (ePhase == TouchPhase::Cancelled && iId < 0)
        {
          for (TouchPoint &oTouch : m_aoAndroidTouches)
            if (oTouch.active)
              oTouch.released = true;
          return;
        }
        TouchPoint *pExisting = nullptr;
        TouchPoint *pFree = nullptr;
        for (TouchPoint &oTouch : m_aoAndroidTouches)
        {
          if (oTouch.active && oTouch.id == iId)
          {
            pExisting = &oTouch;
            break;
          }
          if (!oTouch.active && !pFree)
            pFree = &oTouch;
        }
        if (ePhase == TouchPhase::Began)
        {
          TouchPoint *pTarget = pExisting ? pExisting : pFree;
          if (!pTarget)
            return;
          pTarget->id = iId;
          pTarget->position = v2Position;
          pTarget->active = true;
          pTarget->pressed = true;
          pTarget->released = false;
          m_v2PointerPosition = v2Position;
        }
        else if (ePhase == TouchPhase::Moved)
        {
          if (!pExisting)
            return;
          pExisting->position = v2Position;
          m_v2PointerPosition = v2Position;
        }
        else if (ePhase == TouchPhase::Ended || ePhase == TouchPhase::Cancelled)
        {
          if (!pExisting)
            return;
          pExisting->position = v2Position;
          pExisting->released = true;
          m_v2PointerPosition = v2Position;
        }
      }

      static int32_t OnAndroidInputEvent(::android_app *pApp, AInputEvent *pEvent)
      {
        auto *pSelf = static_cast<CVulkanDevice *>(pApp ? pApp->userData : nullptr);
        if (!pSelf || !pEvent)
          return 0;

        const int32_t iEventType = AInputEvent_getType(pEvent);
        if (iEventType == AINPUT_EVENT_TYPE_MOTION)
        {
          const int32_t iAction = AMotionEvent_getAction(pEvent);
          const int32_t iMasked = iAction & AMOTION_EVENT_ACTION_MASK;
          const std::size_t uPointerIndex =
              (std::size_t)((iAction & AMOTION_EVENT_ACTION_POINTER_INDEX_MASK) >>
                            AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT);
          const std::size_t uPointerCount = AMotionEvent_getPointerCount(pEvent);

          switch (iMasked)
          {
          case AMOTION_EVENT_ACTION_DOWN:
          case AMOTION_EVENT_ACTION_POINTER_DOWN:
            if (uPointerIndex < uPointerCount)
            {
              const std::int64_t iId = (std::int64_t)AMotionEvent_getPointerId(pEvent, uPointerIndex);
              const Vec2 v2Pos{AMotionEvent_getX(pEvent, uPointerIndex), AMotionEvent_getY(pEvent, uPointerIndex)};
              pSelf->ApplyAndroidTouchEvent(iId, v2Pos, TouchPhase::Began);
            }
            return 1;
          case AMOTION_EVENT_ACTION_MOVE:
            for (std::size_t uIdx = 0; uIdx < uPointerCount; ++uIdx)
            {
              const std::int64_t iId = (std::int64_t)AMotionEvent_getPointerId(pEvent, uIdx);
              const Vec2 v2Pos{AMotionEvent_getX(pEvent, uIdx), AMotionEvent_getY(pEvent, uIdx)};
              pSelf->ApplyAndroidTouchEvent(iId, v2Pos, TouchPhase::Moved);
            }
            return 1;
          case AMOTION_EVENT_ACTION_UP:
          case AMOTION_EVENT_ACTION_POINTER_UP:
            if (uPointerIndex < uPointerCount)
            {
              const std::int64_t iId = (std::int64_t)AMotionEvent_getPointerId(pEvent, uPointerIndex);
              const Vec2 v2Pos{AMotionEvent_getX(pEvent, uPointerIndex), AMotionEvent_getY(pEvent, uPointerIndex)};
              pSelf->ApplyAndroidTouchEvent(iId, v2Pos, TouchPhase::Ended);
            }
            return 1;
          case AMOTION_EVENT_ACTION_CANCEL:
            pSelf->ApplyAndroidTouchEvent(-1, {}, TouchPhase::Cancelled);
            return 1;
          default:
            return 0;
          }
        }
        if (iEventType == AINPUT_EVENT_TYPE_KEY)
        {
          const int32_t iKeyCode = AKeyEvent_getKeyCode(pEvent);
          if (iKeyCode == AKEYCODE_BACK)
          {
            const int32_t iKeyAction = AKeyEvent_getAction(pEvent);
            pSelf->m_keyDown[(std::size_t)Key::Escape] = (iKeyAction == AKEY_EVENT_ACTION_DOWN);
            return 1;
          }
        }
        return 0;
      }

      void PumpAndroidEvents(bool bWaitForEvent)
      {
        if (!m_pAndroidApp)
          return;
        int iEvents = 0;
        android_poll_source *pSource = nullptr;
        int iTimeout = bWaitForEvent ? -1 : 0;
        while (true)
        {
          const int iIdent = ALooper_pollOnce(iTimeout, nullptr, &iEvents, reinterpret_cast<void **>(&pSource));
          if (iIdent < 0)
            break;
          if (pSource)
            pSource->process(m_pAndroidApp, pSource);
          if (m_pAndroidApp->destroyRequested != 0)
          {
            m_bAndroidDestroyRequested = true;
            break;
          }
          iTimeout = 0;
        }
      }

      void DestroySwapchainAndSurface()
      {
        if (m_device)
        {
          vkDeviceWaitIdle(m_device);
          m_completedScreenSerial = m_screenSubmitSerial;
          m_completedRtSerial = m_rtSubmitSerial;
          m_renderTargetSubmitted = false;
          FlushAllDeferredDeletes();
          DestroySwapchainResources();
        }
        if (m_surface && m_instance)
        {
          vkDestroySurfaceKHR(m_instance, m_surface, nullptr);
          m_surface = VK_NULL_HANDLE;
        }
      }
#endif
      void DestroySwapchainResources()
      {
        DestroySwapchainResources3D();
        for (auto fb : m_framebuffers)
          vkDestroyFramebuffer(m_device, fb, nullptr);
        m_framebuffers.clear();
        for (VkSemaphore semaphore : m_renderFinished)
          if (semaphore)
            vkDestroySemaphore(m_device, semaphore, nullptr);
        m_renderFinished.clear();
        for (auto view : m_imageViews)
          vkDestroyImageView(m_device, view, nullptr);
        m_imageViews.clear();
        m_images.clear();
        if (m_swapchain)
        {
          vkDestroySwapchainKHR(m_device, m_swapchain, nullptr);
          m_swapchain = VK_NULL_HANDLE;
        }
      }
      bool RecreateSwapchain(bool bRecreateSurface = false)
      {
        // Wait until the framebuffer is drawable before destroying resources tied to its old extent.
        int w = 0, h = 0;
        while (w == 0 || h == 0)
        {
          if (WindowShouldClose())
            return false;
#ifdef _WIN32
          glfwGetFramebufferSize(m_window, &w, &h);
          if (w == 0 || h == 0)
            glfwWaitEvents();
#elif defined(__ANDROID__)
          if (m_pAndroidWindow)
          {
            w = ANativeWindow_getWidth(m_pAndroidWindow);
            h = ANativeWindow_getHeight(m_pAndroidWindow);
          }
          if (w <= 0 || h <= 0)
          {
            w = 0;
            h = 0;
            PumpAndroidEvents(true);
          }
#endif
        }
        Check(vkDeviceWaitIdle(m_device), "vkDeviceWaitIdle swapchain recreation");
        m_completedScreenSerial = m_screenSubmitSerial;
        m_completedRtSerial = m_rtSubmitSerial;
        m_renderTargetSubmitted = false;
        FlushAllDeferredDeletes();
        const VkFormat oldFormat = m_format;
        DestroySwapchainResources();
#ifdef __ANDROID__
        if (bRecreateSurface || !m_surface)
        {
          if (m_surface && m_instance)
          {
            vkDestroySurfaceKHR(m_instance, m_surface, nullptr);
            m_surface = VK_NULL_HANDLE;
          }
          CreateSurface();
          VkBool32 bSupported = VK_FALSE;
          Check(vkGetPhysicalDeviceSurfaceSupportKHR(m_physical, m_families.present, m_surface, &bSupported),
                "vkGetPhysicalDeviceSurfaceSupportKHR");
          if (!bSupported)
            throw std::runtime_error("Present queue does not support recreated Android surface");
        }
#else
        (void)bRecreateSurface;
#endif
        CreateSwapchain();
        CreateImageViews();
        if (m_format != oldFormat)
        {
          for (auto &p : m_pipelines)
          {
            if (p)
              vkDestroyPipeline(m_device, p, nullptr);
            p = VK_NULL_HANDLE;
          }
          if (m_trianglePipeline)
          {
            vkDestroyPipeline(m_device, m_trianglePipeline, nullptr);
            m_trianglePipeline = VK_NULL_HANDLE;
          }
          if (m_screenRenderPass)
          {
            vkDestroyRenderPass(m_device, m_screenRenderPass, nullptr);
            m_screenRenderPass = VK_NULL_HANDLE;
          }
          m_screenRenderPass = CreateRenderPass(m_format, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
          CreateScreenPipelines();
          if (m_3dReady)
            Rebuild3DForFormat();
          for (auto &pair : m_shaders)
          {
            const bool bHad2DPipelines = pair.second.pipelines[0] != VK_NULL_HANDLE;
            for (auto &p : pair.second.pipelines)
            {
              if (p)
                vkDestroyPipeline(m_device, p, nullptr);
              p = VK_NULL_HANDLE;
            }
            if (bHad2DPipelines)
              for (int i = 0; i < 3; ++i)
                pair.second.pipelines[i] =
                  CreateGraphicsPipeline(pair.second.vertexPath, pair.second.fragmentPath, m_screenRenderPass,
                                         m_pipelineLayout, true, (BlendMode)i);
          }
        }
        CreateFramebuffers();
        if (m_bImGuiInitialized)
        {
          const uint32_t uImageCount = std::max<uint32_t>(2u, static_cast<uint32_t>(m_images.size()));
          ImGui_ImplVulkan_SetMinImageCount(uImageCount);
          if (m_format != oldFormat && m_resumePass)
          {
            ImGui_ImplVulkan_PipelineInfo oPipeInfo{};
            oPipeInfo.RenderPass = m_resumePass;
            oPipeInfo.Subpass = 0;
            oPipeInfo.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
            ImGui_ImplVulkan_CreateMainPipeline(&oPipeInfo);
          }
        }
        return true;
      }
      void ResetFrameClock()
      {
        m_lastFrame = std::chrono::steady_clock::now();
        m_frameTime = 1.0f / 60.0f;
      }
      void ThrottleFrame()
      {
        static constexpr float kMaxFrameTime = 0.1f;
        static constexpr float kResumeResetThreshold = 0.25f;
        auto now = std::chrono::steady_clock::now();
        if (m_targetFps)
        {
          auto target = std::chrono::duration<double>(1.0 / m_targetFps);
          auto elapsed = now - m_lastFrame;
          if (elapsed < target)
            std::this_thread::sleep_for(target - elapsed);
        }
        now = std::chrono::steady_clock::now();
        const float fRawDelta = std::chrono::duration<float>(now - m_lastFrame).count();
        if (!std::isfinite(fRawDelta) || fRawDelta < 0.0f || fRawDelta > kResumeResetThreshold)
          m_frameTime = 1.0f / 60.0f;
        else
          m_frameTime = std::min(fRawDelta, kMaxFrameTime);
        m_lastFrame = now;
      }
    };
  } // namespace

  std::unique_ptr<IRenderDevice> CreateVulkanDevice()
  {
    return std::make_unique<CVulkanDevice>();
  }
} // namespace render
#else

#include "render/RenderDevice.h"

namespace render
{
  std::unique_ptr<IRenderDevice> CreateVulkanDevice()
  {
    return nullptr;
  }
} // namespace render

#endif // _WIN32 || __ANDROID__
