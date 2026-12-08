// Host prepends GLSL version and highp precision for ES.
layout(location=0) in uvec4 a_cell;
#ifdef GL_ES
precision highp sampler2D;
#endif
uniform sampler2D u_styles,u_paints;
uniform vec2 u_viewport,u_cell;
uniform uint u_cols;
uniform uvec2 u_clock; // low/high uint32 epoch milliseconds
uniform bool u_reduced,u_ink;
flat out vec4 v_geom,v_xf,v_box,v_info,v_pos,v_s0,v_s1,v_s2,v_s3,v_meta,v_atlas;
// Exact 64-bit integer remainder via base-256 Horner. Period <= 3,600,000;
// intermediate <= 921,599,999, well inside highp uint32.
float phase(uint period){
    if(u_reduced||period==0u)return 0.0;
    uint r=0u;
    for(int i=3;i>=0;--i)r=(r*256u+((u_clock.y>>uint(i*8))&255u))%period;
    for(int i=3;i>=0;--i)r=(r*256u+((u_clock.x>>uint(i*8))&255u))%period;
    return float(r)/float(period);
}
void main(){
    int id=int(a_cell.y&65535u);
    float width=float((a_cell.y>>16u)&3u);
    bool cont=(a_cell.y&262144u)!=0u;
    vec2 cell=vec2(float(a_cell.x%u_cols),float(a_cell.x/u_cols))*u_cell;
    vec2 owner=cell-vec2(cont?u_cell.x:0.0,0.0);
    vec2 owner_size=u_cell*vec2(width,1.0);
    vec4 xf=texelFetch(u_styles,ivec2(0,id),0),meta=texelFetch(u_styles,ivec2(1,id),0),ids=texelFetch(u_styles,ivec2(4,id),0);
    vec2 size=u_ink?owner_size:u_cell;
    v_geom=vec4(cell+size*.5,size);
    v_xf=u_ink?xf:vec4(1,0,1,1);
    if(u_ink)v_geom.y-=meta.x*u_cell.y;
    v_atlas=vec4(float(a_cell.z&65535u),float(a_cell.z>>16u),float(a_cell.w&65535u),float(a_cell.w>>16u));
    float t=meta.z==0.0?0.0:phase(uint(meta.w));
    float opacity=meta.y*(meta.z==1.0?.5+.5*cos(6.283185307179586*t):1.0)*(u_ink?ids.z:1.0);
    v_meta=vec4(meta.z==2.0?t:0.0,opacity,u_ink?1.0:0.0,0.0);
    int paint=int(u_ink?ids.x:ids.y);
    v_box=vec4(owner,owner_size);v_info=vec4(0,1,1,0);v_pos=vec4(0);v_s1=vec4(0);v_s2=vec4(0);v_s3=vec4(0);
    v_s0=texelFetch(u_styles,ivec2(u_ink?2:3,id),0);
    if(paint!=65535){
        if(texelFetch(u_paints,ivec2(7,paint),0).x!=0.0)v_box=texelFetch(u_paints,ivec2(0,paint),0);
        v_info=texelFetch(u_paints,ivec2(1,paint),0);v_pos=texelFetch(u_paints,ivec2(2,paint),0);
        v_s0=texelFetch(u_paints,ivec2(3,paint),0);v_s1=texelFetch(u_paints,ivec2(4,paint),0);
        v_s2=texelFetch(u_paints,ivec2(5,paint),0);v_s3=texelFetch(u_paints,ivec2(6,paint),0);
    }
    vec2 q=vec2(float(gl_VertexID==1||gl_VertexID==3),float(gl_VertexID>=2))-.5;
    vec2 e=.5*vec2(abs(v_xf.x*v_xf.z)*size.x+abs(v_xf.y*v_xf.w)*size.y,
                    abs(v_xf.y*v_xf.z)*size.x+abs(v_xf.x*v_xf.w)*size.y)+vec2(1.0);
    vec2 p=v_geom.xy+2.0*q*e;
    gl_Position=vec4(2.0*p.x/u_viewport.x-1.0,1.0-2.0*p.y/u_viewport.y,0.0,1.0);
    if(u_ink&&a_cell.w==0u)gl_Position=vec4(2,2,0,1);
}
