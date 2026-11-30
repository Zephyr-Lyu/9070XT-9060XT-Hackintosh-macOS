// Cull's high bits are private variant state, never passed to Vulkan as cull flags.
VkPipelineRasterizationProvokingVertexStateCreateInfoEXT gl92PV = { .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_PROVOKING_VERTEX_STATE_CREATE_INFO_EXT };
if (_gl92) {
    rs.cullMode = cull & 3;
    rs.polygonMode = (VkPolygonMode)n48gl92_polygon(cull);
    rs.depthClampEnable = (cull & N48GL_CLAMP) != 0;
    ia.primitiveRestartEnable = n48gl92_restart(cull, strip);
    if (n48gl92_provoking) {
        gl92PV.provokingVertexMode = cull & N48GL_LAST ? VK_PROVOKING_VERTEX_MODE_LAST_VERTEX_EXT : VK_PROVOKING_VERTEX_MODE_FIRST_VERTEX_EXT;
        rs.pNext = &gl92PV;
    }
    ms.pSampleMask = &_gl92Mask; ms.alphaToOneEnable = _gl92AlphaOne;
    cb.logicOpEnable = _gl92LogicOn; cb.logicOp = (VkLogicOp)n48gl92_logic((unsigned)_gl92Logic);
    if (_gl92WriteOff) {
        dss.depthWriteEnable = VK_FALSE;
        dss.front.failOp = dss.front.passOp = dss.front.depthFailOp = VK_STENCIL_OP_KEEP;
        dss.back.failOp = dss.back.passOp = dss.back.depthFailOp = VK_STENCIL_OP_KEEP;
    }
    dyn[ds.dynamicStateCount++] = VK_DYNAMIC_STATE_LINE_WIDTH;
}
