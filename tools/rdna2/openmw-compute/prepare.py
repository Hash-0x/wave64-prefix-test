"""Generate the compute capture harness and upstream shader with its include expanded."""
from pathlib import Path
import sys
here=Path(__file__).resolve().parent

def source():
    helper=(here.parent/'openmw-ripples/ripples.glsl').read_text()
    return (here/'upstream.comp').read_text().replace('#include "lib/water/ripples.glsl"',helper)

def harness():
    s=(here.parent/'capture_vkquake.c').read_text()
    h=s[:s.index('    const VkShaderModule vs=')]
    h=h.replace('argc != 3','argc != 2').replace('basic.vert.spv basic_notex.frag.spv','ripples.comp.spv')
    h=h.replace('VK_QUEUE_GRAPHICS_BIT','VK_QUEUE_COMPUTE_BIT').replace('vkQuake offline fixture','OpenMW offline compute fixture')
    h=h.replace('"quake-%u-%u.%s"','"compute-%u-%u.%s"')
    return h+'''    const VkShaderModule cs=shader(device,argv[1]);
    VkDescriptorSetLayoutBinding bindings[]={
      {.binding=0,.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,.descriptorCount=1,.stageFlags=VK_SHADER_STAGE_COMPUTE_BIT},
      {.binding=1,.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,.descriptorCount=1,.stageFlags=VK_SHADER_STAGE_COMPUTE_BIT},
    };
    VkDescriptorSetLayoutCreateInfo dl={.sType=VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,.bindingCount=2,.pBindings=bindings};
    VkDescriptorSetLayout set; CHECK(vkCreateDescriptorSetLayout(device,&dl,NULL,&set));
    VkPipelineLayoutCreateInfo li={.sType=VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,.setLayoutCount=1,.pSetLayouts=&set};
    VkPipelineLayout layout; CHECK(vkCreatePipelineLayout(device,&li,NULL,&layout));
    VkComputePipelineCreateInfo pc={.sType=VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
        .flags=VK_PIPELINE_CREATE_CAPTURE_INTERNAL_REPRESENTATIONS_BIT_KHR,
        .stage={.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,.stage=VK_SHADER_STAGE_COMPUTE_BIT,.module=cs,.pName="main"},
        .layout=layout};
    VkPipeline pipeline;
    CHECK(vkCreateComputePipelines(device,VK_NULL_HANDLE,1,&pc,NULL,&pipeline));
    dump_executables(device,pipeline);
    vkDestroyPipeline(device,pipeline,NULL);
    vkDestroyPipelineLayout(device,layout,NULL);
    vkDestroyDescriptorSetLayout(device,set,NULL);
    vkDestroyShaderModule(device,cs,NULL);
    vkDestroyDevice(device,NULL);
    vkDestroyInstance(instance,NULL);
    return 0;
}
'''

if __name__=='__main__':
    Path(sys.argv[1]).write_text(source())
    Path(sys.argv[2]).write_text(harness())
