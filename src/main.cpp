#include "window.h"
#include "vulkan_instance.h"
#include "vulkan_surface.h"
#include "physical_device.h"
#include "logical_device.h"
#include "swapchain.h"
#include "swapchain_images.h"
#include "render_pass.h"
#include "frame_buffers.h"
#include "command_pool.h"
#include "command_buffers.h"
#include "shader_module.h"
#include "pipeline.h"
#include "sync_objects.h"
#include "vertex.h"
#include "depth_buffer.h"
#include "uniform_buffer.h"
#include "descriptor_set.h"
#include "frustum.h"
#include "chunk.h"
#include "world.h"
#include "projection.h"

#include <iostream>
#include <glm/gtc/matrix_transform.hpp>
#include <vector>
#include <chrono>
#include <cstring>
#include <cmath>

int main(){
	if(!glfwInit()){
        fprintf(stderr, "Error: Couldnt load GLFW.\n");
		return 1;
    }

	GLFWwindow* window = createWindow(640, 480, "Flux", NULL);
	if(!window){
		fprintf(stderr, "Failed to create window.\n");
		return 1;
	}

	VkInstance instance;
	VkResult instanceResult = createVulkanInstance(&instance);
	if(instanceResult != VK_SUCCESS){
		fprintf(stderr, "Failed to create instance.\n");
		fprintf(stderr, "VkResult code: %d\n", instanceResult);
		return 1;
	}

	VkSurfaceKHR surface;
	VkResult surfaceResult = createVulkanSurface(&instance, window, &surface);
	if(surfaceResult != VK_SUCCESS){
		fprintf(stderr, "Failed to create surface.\n");
		fprintf(stderr, "VkResult code: %d\n", surfaceResult);
		return 1;
	}

	VkPhysicalDevice physicalDevice;
	uint32_t queueFamilyIndex = 0;
	VkResult physicalDeviceResult = selectPhysicalDevice(&instance, &surface, &physicalDevice, &queueFamilyIndex);
	if(physicalDeviceResult != VK_SUCCESS){
		fprintf(stderr, "Failed to find device.\n");
		fprintf(stderr, "VkResult code: %d\n", physicalDeviceResult);
		return 1;
	}

	VkDevice logicalDevice;
	VkQueue queueHandle;
	VkResult logicalDeviceResult = selectLogicalDevice(physicalDevice, queueFamilyIndex, &logicalDevice, &queueHandle);
	if(logicalDeviceResult != VK_SUCCESS){
		fprintf(stderr, "Failed to create logical device.\n");
		fprintf(stderr, "VkResult code: %d\n", logicalDeviceResult);
		return 1;
	}
	
	VkSwapchainKHR swapchain;
	VkFormat format;
	VkExtent2D extent;
	VkResult swapchainResult = createSwapchain(&swapchain, &format, &physicalDevice, &logicalDevice, &surface, window, &extent);
	if(swapchainResult != VK_SUCCESS){
		fprintf(stderr, "Failed to create Swapchain.\n");
		fprintf(stderr, "VkResult code: %d\n", swapchainResult);
		return 1;
	}

	std::vector<VkImage> images;
	std::vector<VkImageView> imageViews;
	VkResult getSwapchainImagesResult = getSwapchainImages(&swapchain, &logicalDevice, images, imageViews, &format);
	if(getSwapchainImagesResult != VK_SUCCESS){
		fprintf(stderr, "Failed to create Swapchain images.\n");
		fprintf(stderr, "VkResult code: %d\n", getSwapchainImagesResult);
		return 1;
	}

	VkRenderPass renderPass;
	VkResult createRenderPassResult = createRenderPass(&logicalDevice, &format, &renderPass);
	if(createRenderPassResult != VK_SUCCESS){
		fprintf(stderr, "Failed to create Render pass.\n");
		fprintf(stderr, "VkResult code: %d\n", createRenderPassResult);
		return 1;
	}

	VkImage depthImage;
	VkDeviceMemory depthDeviceMemory;
	VkImageView depthImageView; 
	VkResult createDepthBufferResult = createDepthBuffer(&physicalDevice, &logicalDevice, &extent, &depthImage, &depthDeviceMemory, &depthImageView);
	if(createDepthBufferResult != VK_SUCCESS){
		fprintf(stderr, "Failed to create Depth Image.\n");
		fprintf(stderr, "VkResult code: %d\n", createDepthBufferResult);
		return 1;
	}

	std::vector<VkFramebuffer> frameBuffers;
	VkResult createFrameBufferResult = createFrameBuffer(&renderPass, imageViews, &logicalDevice, &extent, frameBuffers, &depthImageView);
	if(createFrameBufferResult != VK_SUCCESS){
		fprintf(stderr, "Failed to create Frame Buffer.\n");
		fprintf(stderr, "VkResult code: %d\n", createFrameBufferResult);
		return 1;
	}

	VkCommandPool commandPool;
	VkResult createCommandPoolResult = createCommandPool(&logicalDevice, queueFamilyIndex, &commandPool);
	if(createCommandPoolResult != VK_SUCCESS){
		fprintf(stderr, "Failed to create Command Pool.\n");
		fprintf(stderr, "VkResult code: %d\n", createCommandPoolResult);
		return 1;
	}

	std::vector<VkCommandBuffer> commandBuffers(imageViews.size());
	VkResult allocateCommandBuffersResult = allocateCommandBuffers(&logicalDevice, &commandPool, static_cast<uint32_t>(imageViews.size()), commandBuffers);
	if(allocateCommandBuffersResult != VK_SUCCESS){
		fprintf(stderr, "Failed to allocate Command Buffers.\n");
		fprintf(stderr, "VkResult code: %d\n", allocateCommandBuffersResult);
		return 1;
	}	

	//Vert file
	VkShaderModule shaderModuleVert;
	VkResult createShaderModuleResultVert = createShaderModule(&logicalDevice, &shaderModuleVert, "/home/kina/Documents/Flux/shaders/cube.vert.spv");
	if(createShaderModuleResultVert != VK_SUCCESS){
		fprintf(stderr, "Failed to create Shader Module for .vert file.\n");
		fprintf(stderr, "VkResult code: %d\n", createShaderModuleResultVert);
		return 1;
	}

	//Frag file
	VkShaderModule shaderModuleFrag;
	VkResult createShaderModuleResultFrag = createShaderModule(&logicalDevice, &shaderModuleFrag, "/home/kina/Documents/Flux/shaders/cube.frag.spv");
	if(createShaderModuleResultFrag != VK_SUCCESS){
		fprintf(stderr, "Failed to create Shader Module for .frag file.\n");
		fprintf(stderr, "VkResult code: %d\n", createShaderModuleResultFrag);
		return 1;
	}

	std::vector<VkSemaphore> imageSemaphores(imageViews.size());
	std::vector<VkSemaphore> renderSemaphores(imageViews.size());
	VkFence frameFence;
	VkResult syncObjectsResult = syncObjects(imageSemaphores, renderSemaphores, &frameFence, static_cast<uint32_t>(imageViews.size()), &logicalDevice);
	if(syncObjectsResult != VK_SUCCESS){
		fprintf(stderr, "Failed to sync objects.\n");
		fprintf(stderr, "VkResult code: %d\n", syncObjectsResult);
		return 1;
	}

	std::vector<Chunk> chunks = generateWorld();

	validateVoxelIndexing(chunks[0]);
	
	constexpr uint32_t fallingChunkIndex = 10;

	for(int i = 4; i < 7; i++){
		const uint32_t fallingVoxelIndex = static_cast<uint32_t>(getVoxelIndex(chunks[fallingChunkIndex], i, 5, 2));
		if(i > 3 && i < 6){
			chunks[fallingChunkIndex].xBondHealth[fallingVoxelIndex] = 255;
		}
		chunks[fallingChunkIndex].materials[fallingVoxelIndex] = MaterialType::STONE;
		chunks[fallingChunkIndex].energies[fallingVoxelIndex] = temperatureToEnergy(initialTemperature, MaterialType::STONE);
		refreshVoxelTemperature(chunks[fallingChunkIndex], fallingVoxelIndex);
		wakeVoxel(chunks[fallingChunkIndex].active, fallingVoxelIndex);
		wakeVoxel(chunks[fallingChunkIndex].supportChanged, fallingVoxelIndex);
	}
	
	VkResult createChunkBufferResult;
	for(Chunk& chunk : chunks){
		fillFaceRenderList(chunk);
		createChunkBufferResult = createChunkBuffer(&logicalDevice, &physicalDevice, chunk); 
		if(createChunkBufferResult != VK_SUCCESS){
			fprintf(stderr, "Failed to create chunk buffer.\n");
			fprintf(stderr, "VkResult code: %d\n", createChunkBufferResult);
			return 1;
		}
		memcpy(chunk.memoryMap, chunk.faceRenderList.data(), sizeof(FaceInstance) * chunk.faceRenderList.size());
	}

	VkBuffer uniformBuffer;
	VkDeviceMemory uniformDeviceMemory;
	void* uniformMemoryMap;
	VkResult createUniformBufferResult = createUniformBuffer(&logicalDevice, &physicalDevice, &uniformBuffer, &uniformDeviceMemory, &uniformMemoryMap);
	if(createUniformBufferResult != VK_SUCCESS){
		fprintf(stderr, "Failed to create uniform Buffer.\n");
		fprintf(stderr, "VkResult code: %d\n", createUniformBufferResult);
		return 1;
	}

	VkDescriptorSetLayout descriptorSetLayout;
	VkResult createDescriptorLayoutResult = createDescriptorLayout(&logicalDevice, &descriptorSetLayout);
	if(createDescriptorLayoutResult != VK_SUCCESS){
		fprintf(stderr, "Failed to create the Descriptor Layout.\n");
		fprintf(stderr, "VkResult code: %d\n", createDescriptorLayoutResult);
		return 1;
	}

	VkDescriptorPool descriptorPool;
	VkResult createDescriptorPoolResult = createDescriptorPool(&logicalDevice, &descriptorPool);
	if(createDescriptorPoolResult != VK_SUCCESS){
		fprintf(stderr, "Failed to create the Descriptor Pool.\n");
		fprintf(stderr, "VkResult code: %d\n", createDescriptorPoolResult);
		return 1;
	}

	VkDescriptorSet descriptorSet;
	VkResult allocateDescriptorSetResult = allocateDescriptorSet(&logicalDevice, &descriptorPool, &descriptorSetLayout, &descriptorSet);
	if(allocateDescriptorSetResult != VK_SUCCESS){
		fprintf(stderr, "Failed to allocate the Descriptor Set.\n");
		fprintf(stderr, "VkResult code: %d\n", allocateDescriptorSetResult);
		return 1;
	}

	updateUniformBuffer(&logicalDevice, &descriptorSet, &uniformBuffer);

	VkPipeline pipeline;
	VkPipelineLayout pipelineLayout;
	VkViewport viewport;
	viewport.width = static_cast<float>(extent.width);
	viewport.height = static_cast<float>(extent.height);
	viewport.x = 0.0f;
	viewport.y = 0.0f;
	viewport.minDepth = 0.0f;
	viewport.maxDepth = 1.0f;
	VkRect2D scissors;
	scissors.offset = {0, 0};
	scissors.extent = extent;
	VkResult createPipelineResult = createPipeline(&pipeline, &renderPass, &logicalDevice, &pipelineLayout, &shaderModuleVert, &shaderModuleFrag, &viewport, &scissors, &descriptorSetLayout);
	if(createPipelineResult != VK_SUCCESS){
		fprintf(stderr, "Failed to create Pipeline.\n");
		fprintf(stderr, "VkResult code: %d\n", createPipelineResult);
		return 1;
	}

	uint32_t imageIndex = 0;
	uint32_t currentFrame = 0;
	VkDeviceSize deviceSize = 0;
	std::array<glm::vec4, 6> frustum;
	std::array<VkClearValue, 2> clearValues = {};
	clearValues[0] = {0.0f, 0.0f, 0.0f, 1.0f};
	clearValues[1] = {1.0f, 0};
	float speed = 8.0f; //Units per second
	glm::vec3 eye = glm::vec3(2.0f, -2.0f, 2.0f);
	glm::vec3 direction = glm::normalize(glm::vec3(-1.0f, 1.0f, -1.0f));
	glm::mat4 view;
	float yaw = 0.0f, pitch = 0.0f;
	double lastX = 0.0, lastY = 0.0, currentX = 0.0, currentY = 0.0;
	int visibleChunks = 0;
	size_t totalFaces = 0;
	size_t totalActiveVoxels = 0;
	uint64_t totalEnergy = 0;
	float sensitivity = 0.001f;
	const double dt = 1.0 / 60.0;

	constexpr double timeScale = 0.1;

	glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
	std::chrono::steady_clock::time_point previousFrameStart = std::chrono::steady_clock::now();
	double elapsedTime = 0.0;
	double scaledElapsedTime = 0.0;
	double accumulator = 0.0;
	double printTimer = 0.0;
	int frameCount = 0;
	int ticksSincePrint = 0;
	uint64_t totalTicks = 0;
	double totalTickCost = 0.0;
	const int maxTicksPerFrame = 5; 
	while(!glfwWindowShouldClose(window)){
		std::chrono::steady_clock::time_point frameStart = std::chrono::steady_clock::now();
		elapsedTime = std::chrono::duration<double>(frameStart - previousFrameStart).count();
		previousFrameStart = frameStart;
		glfwPollEvents();
		scaledElapsedTime = elapsedTime * timeScale;
		accumulator += scaledElapsedTime;
		int ticks = 0;
		while(accumulator >= dt && ticks < maxTicksPerFrame){ //Simulate loop
			std::chrono::steady_clock::time_point simulateTimePrev = std::chrono::steady_clock::now();
			checkClusterSupport(chunks, dt);
			for(size_t i = 0; i < chunks.size(); i++){ 
				computeFalling(chunks, i, totalTicks, dt);			
			}
			for(Chunk& chunk : chunks){
				for(uint32_t index : chunk.nextActive.voxelIndices){
					wakeVoxel(chunk.active, index);
				}
				for(uint32_t index : chunk.vacated.voxelIndices){
					chunk.vacated.voxelFlags[index] = 0;
				}
				chunk.vacated.voxelIndices.clear();
			}
			for(Chunk& chunk : chunks){ 
				updateTemperatures(chunk);
			}
			for(size_t i = 0; i < chunks.size(); i++){ //Compute loop
				computeHeatFlow(chunks, i, dt);
			}
			std::chrono::steady_clock::time_point simulateTimePost = std::chrono::steady_clock::now();
			ticksSincePrint++;
			totalTickCost += std::chrono::duration<double, std::milli>(simulateTimePost - simulateTimePrev).count();
			for(Chunk& chunk : chunks){ //Apply loop
				applyHeatFlow(chunk);
			}
			totalTicks++;
			accumulator -= dt;
			ticks++;
		}
		if(ticks == maxTicksPerFrame){
			accumulator = 0;
		}
		vkWaitForFences(logicalDevice, 1, &frameFence, VK_TRUE, UINT64_MAX); //Infinite wait
		for(Chunk& chunk : chunks){
			fillFaceRenderList(chunk);
			assert(chunk.faceRenderList.size() <= maxFacesPerChunk && "More faces than the chunk buffer can hold.");
			memcpy(chunk.memoryMap, chunk.faceRenderList.data(), sizeof(FaceInstance) * chunk.faceRenderList.size());
		}
		vkResetFences(logicalDevice, 1, &frameFence);
		vkAcquireNextImageKHR(logicalDevice, swapchain, UINT64_MAX, imageSemaphores[currentFrame], VK_NULL_HANDLE, &imageIndex); //Takes either a semaphore OR a fence to signal
		vkResetCommandBuffer(commandBuffers[imageIndex], 0);
		VkCommandBufferBeginInfo commandBufferBeginInfo {};
		commandBufferBeginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
		vkBeginCommandBuffer(commandBuffers[imageIndex], &commandBufferBeginInfo);
		VkRenderPassBeginInfo renderPassBeginInfo {};
		renderPassBeginInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
		renderPassBeginInfo.renderPass = renderPass;
		renderPassBeginInfo.framebuffer = frameBuffers[imageIndex];
		renderPassBeginInfo.renderArea = scissors;
		renderPassBeginInfo.clearValueCount = 2;
		renderPassBeginInfo.pClearValues = clearValues.data();
		int w = glfwGetKey(window, GLFW_KEY_W);
		int s = glfwGetKey(window, GLFW_KEY_S);
		int a = glfwGetKey(window, GLFW_KEY_A);
		int d = glfwGetKey(window, GLFW_KEY_D);
		int space = glfwGetKey(window, GLFW_KEY_SPACE);
		int shift = glfwGetKey(window, GLFW_KEY_LEFT_SHIFT);
		glfwGetCursorPos(window, &currentX, &currentY);
		yaw += static_cast<float>(currentX - lastX) * -sensitivity;
		pitch += static_cast<float>(currentY - lastY) * sensitivity;
		pitch = glm::clamp(pitch, -1.55f, 1.55f);
		direction.x = std::cos(yaw) * std::cos(pitch);
		direction.y = std::sin(pitch);
		direction.z = std::sin(yaw) * std::cos(pitch);
		lastX = currentX;
		lastY = currentY;
		glm::vec3 flatDirection = glm::normalize(glm::vec3(direction.x, 0.0f, direction.z));
		const float frameTime = static_cast<float>(elapsedTime);
		if(w == GLFW_PRESS){
			eye += flatDirection * speed * frameTime;	
		}
		else if(s == GLFW_PRESS){
			eye -= flatDirection * speed * frameTime;
		}
		if(a == GLFW_PRESS){
			eye += glm::normalize(glm::cross(glm::vec3(0.0f, -1.0f, 0.0f), direction)) * speed * frameTime;
		}
		else if(d == GLFW_PRESS){
			eye += glm::normalize(glm::cross(direction, glm::vec3(0.0f, -1.0f, 0.0f))) * speed * frameTime;
		}
		if(space == GLFW_PRESS){
			eye += glm::vec3(0.0f, -1.0f, 0.0f) * speed * frameTime;
		}
		else if(shift == GLFW_PRESS){
			eye += glm::vec3(0.0f, 1.0f, 0.0f) * speed * frameTime;
		}
		UniformBuffer ubo;
		glm::mat4 projection = buildPerspective(glm::radians(45.0f), static_cast<float>(extent.width) / static_cast<float>(extent.height), 0.1f, 100.0f);
		view = glm::lookAt(eye, eye + direction, glm::vec3(0.0f, -1.0f, 0.0f));
		projection[1][1] *= -1;
		ubo.Projection = projection;
		ubo.View = view;
		memcpy(uniformMemoryMap, &ubo, sizeof(UniformBuffer));
		vkCmdBeginRenderPass(commandBuffers[imageIndex], &renderPassBeginInfo, VK_SUBPASS_CONTENTS_INLINE);
		vkCmdBindPipeline(commandBuffers[imageIndex], VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
		vkCmdBindDescriptorSets(commandBuffers[imageIndex], VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout, 0, 1, &descriptorSet, 0, nullptr);
		glm::mat4 VP = projection * view;
		frustum = getFrustum(VP);
		visibleChunks = 0;
		totalFaces = 0;
		for(Chunk& chunk : chunks){ //Draw Loop
			if(isChunkVisible(frustum, chunk.position, chunk.size)){
				vkCmdBindVertexBuffers(commandBuffers[imageIndex], 1, 1, &chunk.chunkBuffer, &deviceSize);
				vkCmdDraw(commandBuffers[imageIndex], verticesPerFace, static_cast<uint32_t>(chunk.faceRenderList.size()), 0, 0);
				visibleChunks++;
			}
			totalFaces += chunk.faceRenderList.size();
		}
		vkCmdEndRenderPass(commandBuffers[imageIndex]);
		vkEndCommandBuffer(commandBuffers[imageIndex]);
		VkSubmitInfo submitInfo {};
		submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
		submitInfo.waitSemaphoreCount = 1; //Render only needs to wait on imageSemaphore
		submitInfo.pWaitSemaphores = &imageSemaphores[currentFrame];
		VkFlags pipelineStageFlags {};
		pipelineStageFlags = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
		submitInfo.pWaitDstStageMask = &pipelineStageFlags;
		submitInfo.commandBufferCount = 1;
		submitInfo.pCommandBuffers = &commandBuffers[imageIndex];
		submitInfo.signalSemaphoreCount = 1;
		submitInfo.pSignalSemaphores = &renderSemaphores[imageIndex];
		vkQueueSubmit(queueHandle, 1, &submitInfo, frameFence);
		VkPresentInfoKHR presentInfoKHR {};
		presentInfoKHR.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
		presentInfoKHR.waitSemaphoreCount = 1; //Present only needs to wait on renderSemaphore
		presentInfoKHR.pWaitSemaphores = &renderSemaphores[imageIndex];
		presentInfoKHR.swapchainCount = 1;
		presentInfoKHR.pSwapchains = &swapchain;
		presentInfoKHR.pImageIndices = &imageIndex;
		vkQueuePresentKHR(queueHandle, &presentInfoKHR);
		currentFrame = (currentFrame + 1) % static_cast<uint32_t>(imageSemaphores.size());
		printTimer += elapsedTime;
		frameCount++;
		if(printTimer >= 1.0){
			totalActiveVoxels = 0;
			totalEnergy = 0;
			for(Chunk& chunk : chunks){ 
				totalActiveVoxels += chunk.active.voxelIndices.size();
				totalEnergy += getChunkEnergy(chunk) + getChunkHeightEnergy(chunk) + getChunkKineticEnergy(chunk);
			}
			std::cout << "FPS: " << frameCount / printTimer << "\n";
			std::cout << "Elapsed simulated time: " << static_cast<double>(totalTicks) * dt << "s" << "\n";
			if(ticksSincePrint > 0){
				std::cout << "Tick cost: " << totalTickCost / ticksSincePrint << "ms" << "\n";
			}
			std::cout << "Total Chunks: " << chunks.size() << " / Visible Chunks: " << visibleChunks << "\n";
			std::cout << "Total Faces: " << totalFaces << "\n";
			std::cout << "Total Energy: " << totalEnergy << "\n";
			std::cout << "Total active voxels: " << totalActiveVoxels << "\n";
			printTimer -= 1.0;
			frameCount = 0;
			ticksSincePrint = 0;
			totalTickCost = 0;
		}
	}

	vkDeviceWaitIdle(logicalDevice); //Waits for GPU work to finish before destroying anything

	vkDestroyDescriptorSetLayout(logicalDevice, descriptorSetLayout, nullptr);
	vkDestroyDescriptorPool(logicalDevice, descriptorPool, nullptr);
	for(Chunk& chunk : chunks){
		vkDestroyBuffer(logicalDevice, chunk.chunkBuffer, nullptr);
		vkFreeMemory(logicalDevice, chunk.chunkMemory, nullptr);
	}
	vkDestroyBuffer(logicalDevice, uniformBuffer, nullptr);
	vkFreeMemory(logicalDevice, uniformDeviceMemory, nullptr);
	vkDestroyImage(logicalDevice, depthImage, nullptr);
	vkFreeMemory(logicalDevice, depthDeviceMemory, nullptr);
	vkDestroyImageView(logicalDevice, depthImageView, nullptr);
	for(VkSemaphore imageSemaphore : imageSemaphores){
		vkDestroySemaphore(logicalDevice, imageSemaphore, nullptr);
	}
	for(VkSemaphore renderSemaphore : renderSemaphores){
		vkDestroySemaphore(logicalDevice, renderSemaphore, nullptr);
	}
	vkDestroyFence(logicalDevice, frameFence, nullptr);
	vkDestroyPipeline(logicalDevice, pipeline, nullptr);
	vkDestroyPipelineLayout(logicalDevice, pipelineLayout, nullptr);
	vkDestroyShaderModule(logicalDevice, shaderModuleVert, nullptr);
	vkDestroyShaderModule(logicalDevice, shaderModuleFrag, nullptr);
	vkDestroyCommandPool(logicalDevice, commandPool, nullptr);
	for(VkFramebuffer frameBuffer : frameBuffers){
		vkDestroyFramebuffer(logicalDevice, frameBuffer, nullptr);
	}
	vkDestroyRenderPass(logicalDevice, renderPass, nullptr);
	for(VkImageView imageView : imageViews){
		vkDestroyImageView(logicalDevice, imageView, nullptr);
	}
	vkDestroySwapchainKHR(logicalDevice, swapchain, nullptr);
	vkDestroyDevice(logicalDevice, nullptr);
	vkDestroySurfaceKHR(instance, surface, nullptr);
	vkDestroyInstance(instance, nullptr);
	glfwDestroyWindow(window);
	glfwTerminate();

	return 0;
}