/* Compile Vulkan graphics shaders offline. No queues, surfaces or draws. */
#include <vulkan/vulkan.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { VkResult status = (x); if (status != VK_SUCCESS) { \
    fprintf(stderr, "%s -> %d\n", #x, status); exit(1); } } while (0)

static VkShaderModule shader(VkDevice device, const char* name) {
    FILE* f = fopen(name, "rb");
    if (!f || fseek(f, 0, SEEK_END)) exit(2);
    long n = ftell(f);
    if (n <= 0 || n > 1024 * 1024 || n % 4) exit(2);
    rewind(f);
    uint32_t* bytes = malloc((size_t)n);
    if (!bytes || fread(bytes, 1, (size_t)n, f) != (size_t)n) exit(2);
    fclose(f);
    VkShaderModuleCreateInfo i = {.sType=VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,.codeSize=(size_t)n,.pCode=bytes};
    VkShaderModule result;
    CHECK(vkCreateShaderModule(device, &i, NULL, &result));
    free(bytes);
    return result;
}

static void dump_executables(VkDevice device, VkPipeline pipeline) {
    PFN_vkGetPipelineExecutablePropertiesKHR get =
        (PFN_vkGetPipelineExecutablePropertiesKHR)vkGetDeviceProcAddr(device,"vkGetPipelineExecutablePropertiesKHR");
    PFN_vkGetPipelineExecutableInternalRepresentationsKHR reps =
        (PFN_vkGetPipelineExecutableInternalRepresentationsKHR)vkGetDeviceProcAddr(device,"vkGetPipelineExecutableInternalRepresentationsKHR");
    if (!get || !reps) exit(3);
    VkPipelineInfoKHR p={.sType=VK_STRUCTURE_TYPE_PIPELINE_INFO_KHR,.pipeline=pipeline};
    uint32_t count=0; CHECK(get(device,&p,&count,NULL));
    if (!count || count > 16) exit(3);
    VkPipelineExecutablePropertiesKHR stages[16]={0};
    for(uint32_t n=0;n<count;++n) stages[n].sType=VK_STRUCTURE_TYPE_PIPELINE_EXECUTABLE_PROPERTIES_KHR;
    CHECK(get(device,&p,&count,stages));
    for(uint32_t n=0;n<count;++n) {
        printf("Executable %u: %x %s, subgroup %u\n",n,stages[n].stages,stages[n].name,stages[n].subgroupSize);
        VkPipelineExecutableInfoKHR i={.sType=VK_STRUCTURE_TYPE_PIPELINE_EXECUTABLE_INFO_KHR,.pipeline=pipeline,.executableIndex=n};
        uint32_t amount=0;
        CHECK(reps(device,&i,&amount,NULL));
        if(amount>16) exit(3);
        VkPipelineExecutableInternalRepresentationKHR data[16]={0};
        for(uint32_t j=0;j<amount;++j) data[j].sType=VK_STRUCTURE_TYPE_PIPELINE_EXECUTABLE_INTERNAL_REPRESENTATION_KHR;
        CHECK(reps(device,&i,&amount,data));
        for(uint32_t j=0;j<amount;++j) {
            if(data[j].dataSize>4u*1024u*1024u) exit(3);
            data[j].pData=malloc(data[j].dataSize);
            if(!data[j].pData) exit(3);
        }
        CHECK(reps(device,&i,&amount,data));
        for(uint32_t j=0;j<amount;++j) {
            char filename[64];
            snprintf(filename,sizeof(filename),"quake-%u-%u.%s",n,j,data[j].isText?"txt":"bin");
            FILE* f=fopen(filename,"wb");
            if(!f || fwrite(data[j].pData,1,data[j].dataSize,f)!=data[j].dataSize) exit(3);
            fclose(f);
            printf("%s %s: %zu bytes\n",filename,data[j].name,data[j].dataSize);
            free(data[j].pData);
        }
    }
}

int main(int argc, char** argv) {
    if (argc != 3 || !getenv("RADV_FORCE_FAMILY") || strcmp(getenv("RADV_FORCE_FAMILY"), "NAVI21") != 0) {
        fputs("Usage: RADV_FORCE_FAMILY=NAVI21 capture basic.vert.spv basic_notex.frag.spv\n", stderr);
        return 2;
    }
    VkApplicationInfo app = {.sType=VK_STRUCTURE_TYPE_APPLICATION_INFO,.pApplicationName="vkQuake offline fixture",.apiVersion=VK_API_VERSION_1_2};
    VkInstanceCreateInfo ci = {.sType=VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,.pApplicationInfo=&app};
    VkInstance instance;
    CHECK(vkCreateInstance(&ci, NULL, &instance));
    VkPhysicalDevice physical[8]; uint32_t count=8;
    CHECK(vkEnumeratePhysicalDevices(instance, &count, physical));
    VkPhysicalDevice selected = VK_NULL_HANDLE;
    for (uint32_t i=0; i<count; ++i) {
        VkPhysicalDeviceProperties p;
        vkGetPhysicalDeviceProperties(physical[i], &p);
        printf("Device: %s (%04x:%04x)\n",p.deviceName,p.vendorID,p.deviceID);
        if (p.vendorID == 0x1002 && strstr(p.deviceName, "Null hardware") && strstr(p.deviceName, "NAVI21")) selected=physical[i];
    }
    if (!selected) return 3;
    uint32_t families=0;
    vkGetPhysicalDeviceQueueFamilyProperties(selected,&families,NULL);
    if (!families || families > 32) return 3;
    VkQueueFamilyProperties props[32];
    vkGetPhysicalDeviceQueueFamilyProperties(selected,&families,props);
    uint32_t family=0;
    while (family<families && !(props[family].queueFlags & VK_QUEUE_GRAPHICS_BIT)) ++family;
    if (family==families) return 3;
    const float priority=1.0f;
    VkDeviceQueueCreateInfo qi={.sType=VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,.queueFamilyIndex=family,.queueCount=1,.pQueuePriorities=&priority};
    uint32_t extension_count=0;
    CHECK(vkEnumerateDeviceExtensionProperties(selected,NULL,&extension_count,NULL));
    VkExtensionProperties* extensions = calloc(extension_count,sizeof(*extensions));
    CHECK(vkEnumerateDeviceExtensionProperties(selected,NULL,&extension_count,extensions));
    for (uint32_t j=0; j<extension_count; ++j) {
        const char* name=extensions[j].extensionName;
        if (strstr(name,"pipeline_executable") || strstr(name,"pipeline_binary") || strstr(name,"shader_info"))
            puts(name);
    }
    free(extensions);
    const char* extension=VK_KHR_PIPELINE_EXECUTABLE_PROPERTIES_EXTENSION_NAME;
    VkPhysicalDevicePipelineExecutablePropertiesFeaturesKHR exec_features={
        .sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PIPELINE_EXECUTABLE_PROPERTIES_FEATURES_KHR,.pipelineExecutableInfo=VK_TRUE};
    VkDeviceCreateInfo di={.sType=VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,.pNext=&exec_features,
                           .queueCreateInfoCount=1,.pQueueCreateInfos=&qi,
                           .enabledExtensionCount=1,.ppEnabledExtensionNames=&extension};
    VkDevice device;
    CHECK(vkCreateDevice(selected,&di,NULL,&device));
    const VkShaderModule vs=shader(device,argv[1]), ps=shader(device,argv[2]);
    VkPipelineShaderStageCreateInfo stages[]={
        {.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,.stage=VK_SHADER_STAGE_VERTEX_BIT,.module=vs,.pName="main"},
        {.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,.stage=VK_SHADER_STAGE_FRAGMENT_BIT,.module=ps,.pName="main"},
    };
    VkPushConstantRange pc={.stageFlags=VK_SHADER_STAGE_VERTEX_BIT|VK_SHADER_STAGE_FRAGMENT_BIT,.size=80};
    VkPipelineLayoutCreateInfo li={.sType=VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,.pushConstantRangeCount=1,.pPushConstantRanges=&pc};
    VkPipelineLayout layout; CHECK(vkCreatePipelineLayout(device,&li,NULL,&layout));
    VkAttachmentDescription attachment={.format=VK_FORMAT_R8G8B8A8_UNORM,.samples=VK_SAMPLE_COUNT_1_BIT,
        .loadOp=VK_ATTACHMENT_LOAD_OP_CLEAR,.storeOp=VK_ATTACHMENT_STORE_OP_STORE,
        .initialLayout=VK_IMAGE_LAYOUT_UNDEFINED,.finalLayout=VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkAttachmentReference reference={.attachment=0,.layout=VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription subpass={.pipelineBindPoint=VK_PIPELINE_BIND_POINT_GRAPHICS,.colorAttachmentCount=1,.pColorAttachments=&reference};
    VkRenderPassCreateInfo ri={.sType=VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,.attachmentCount=1,.pAttachments=&attachment,
         .subpassCount=1,.pSubpasses=&subpass};
    VkRenderPass render; CHECK(vkCreateRenderPass(device,&ri,NULL,&render));
    VkVertexInputBindingDescription binding={.binding=0,.stride=24,.inputRate=VK_VERTEX_INPUT_RATE_VERTEX};
    VkVertexInputAttributeDescription attributes[]={
        {.location=0,.binding=0,.format=VK_FORMAT_R32G32B32_SFLOAT,.offset=0},
        {.location=1,.binding=0,.format=VK_FORMAT_R32G32_SFLOAT,.offset=12},
        {.location=2,.binding=0,.format=VK_FORMAT_R8G8B8A8_UNORM,.offset=20},
    };
    VkPipelineVertexInputStateCreateInfo vi={.sType=VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
        .vertexBindingDescriptionCount=1,.pVertexBindingDescriptions=&binding,
        .vertexAttributeDescriptionCount=3,.pVertexAttributeDescriptions=attributes};
    VkPipelineInputAssemblyStateCreateInfo ia={.sType=VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
        .topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST};
    VkViewport vp={.width=320,.height=180,.maxDepth=1};
    VkRect2D rect={.extent={320,180}};
    VkPipelineViewportStateCreateInfo vv={.sType=VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
        .viewportCount=1,.pViewports=&vp,.scissorCount=1,.pScissors=&rect};
    VkPipelineRasterizationStateCreateInfo rs={.sType=VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
        .polygonMode=VK_POLYGON_MODE_FILL,.cullMode=VK_CULL_MODE_NONE,.lineWidth=1};
    VkPipelineMultisampleStateCreateInfo ms={.sType=VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,.rasterizationSamples=VK_SAMPLE_COUNT_1_BIT};
    VkPipelineColorBlendAttachmentState ba={.blendEnable=VK_TRUE,.srcColorBlendFactor=VK_BLEND_FACTOR_SRC_ALPHA,
        .dstColorBlendFactor=VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,.colorBlendOp=VK_BLEND_OP_ADD,
        .srcAlphaBlendFactor=VK_BLEND_FACTOR_ONE,.dstAlphaBlendFactor=VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
        .alphaBlendOp=VK_BLEND_OP_ADD,.colorWriteMask=15};
    VkPipelineColorBlendStateCreateInfo blend={.sType=VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
        .attachmentCount=1,.pAttachments=&ba};
    VkGraphicsPipelineCreateInfo p={.sType=VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,.flags=VK_PIPELINE_CREATE_CAPTURE_INTERNAL_REPRESENTATIONS_BIT_KHR,.stageCount=2,.pStages=stages,
        .pVertexInputState=&vi,.pInputAssemblyState=&ia,.pViewportState=&vv,.pRasterizationState=&rs,
        .pMultisampleState=&ms,.pColorBlendState=&blend,.layout=layout,.renderPass=render};
    VkPipeline pipeline;
    CHECK(vkCreateGraphicsPipelines(device,VK_NULL_HANDLE,1,&p,NULL,&pipeline));
    dump_executables(device,pipeline);
    vkDestroyPipeline(device,pipeline,NULL);
    vkDestroyRenderPass(device,render,NULL);
    vkDestroyPipelineLayout(device,layout,NULL);
    vkDestroyShaderModule(device,ps,NULL);
    vkDestroyShaderModule(device,vs,NULL);
    vkDestroyDevice(device,NULL);
    vkDestroyInstance(instance,NULL);
    return 0;
}
