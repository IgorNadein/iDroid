// SPDX-License-Identifier: GPL-3.0-or-later
#version 450
// Supply the original AIR fixture's location-0 float4 varying.
layout(location=0) out vec4 source;
void main() {
    vec2 p[3]=vec2[](vec2(-1,-1),vec2(3,-1),vec2(-1,3));
    gl_Position=vec4(p[gl_VertexIndex],0,1);
    source=(gl_InstanceIndex%2==0)?vec4(0.25,-0.125,0.375,0.25):vec4(-0.2,0.4,0.1,0.5);
}
