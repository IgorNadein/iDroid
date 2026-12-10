// SPDX-License-Identifier: GPL-3.0-or-later
#version 450
layout(input_attachment_index=0,set=0,binding=0) uniform subpassInput prevRGB;
layout(input_attachment_index=1,set=0,binding=1) uniform subpassInput prevAlpha;
layout(location=0) flat in int layer;
layout(location=0) out vec4 nextRGB;
layout(location=1) out vec4 nextAlpha;
void main() {
    vec3 dst=roundEven(subpassLoad(prevRGB).rgb*1023.0);
    float ac=roundEven(subpassLoad(prevAlpha).r*255.0);
    float da=ac/255.0;
    vec3 src=(layer%2==0)?vec3(0.25,-0.125,0.375):vec3(-0.2,0.4,0.1);
    float sa=(layer%2==0)?0.25:0.5;
    // Destination-over, including negative extended-range source colors.
    // Read both previous planes in rasterization order; write both new codes.
    // For destination factor one, the XR bias cancels algebraically.
    vec3 code=clamp(roundEven(dst+src*((1.0-da)*510.0)),0.0,1023.0);
    // Interior of the intended UNORM code cell, as in the XR encoder.
    nextRGB=vec4(min((code+0.125)/1023.0,1.0),0.0);
    nextAlpha=vec4(min((roundEven(ac+sa*(255.0-ac))+0.125)/255.0,1.0),0,0,0);
}
