// Host prepends #version 330 core or #version 300 es + highp precision.
layout(location=0) in vec4 a_geom;
layout(location=1) in vec4 a_xf;
layout(location=2) in vec4 a_box;
layout(location=3) in vec4 a_info;
layout(location=4) in vec4 a_pos;
layout(location=5) in vec4 a_s0;
layout(location=6) in vec4 a_s1;
layout(location=7) in vec4 a_s2;
layout(location=8) in vec4 a_s3;
layout(location=9) in vec4 a_meta;
layout(location=10) in vec4 a_atlas;
uniform vec2 u_viewport;
flat out vec4 v_geom,v_xf,v_box,v_info,v_pos,v_s0,v_s1,v_s2,v_s3,v_meta,v_atlas;
void main(){
    vec2 q=vec2(float(gl_VertexID==1||gl_VertexID==3),float(gl_VertexID>=2))-.5;
    // A conservative one-pixel expanded AABB avoids rasterization tie rules
    // at reflected/rotated edges. Fragment shader tests actual owner bounds.
    vec2 e=.5*vec2(abs(a_xf.x*a_xf.z)*a_geom.z+abs(a_xf.y*a_xf.w)*a_geom.w,
                    abs(a_xf.y*a_xf.z)*a_geom.z+abs(a_xf.x*a_xf.w)*a_geom.w)+vec2(1.0);
    vec2 p=a_geom.xy+2.0*q*e;
    gl_Position=vec4(2.0*p.x/u_viewport.x-1.0,1.0-2.0*p.y/u_viewport.y,0.0,1.0);
    v_geom=a_geom;v_xf=a_xf;v_box=a_box;v_info=a_info;v_pos=a_pos;
    v_s0=a_s0;v_s1=a_s1;v_s2=a_s2;v_s3=a_s3;v_meta=a_meta;v_atlas=a_atlas;
}
