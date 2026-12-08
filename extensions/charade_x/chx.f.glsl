// Host prepends #version 330 core or #version 300 es + highp precision.
flat in vec4 v_geom,v_xf,v_box,v_info,v_pos,v_s0,v_s1,v_s2,v_s3,v_meta,v_atlas;
uniform vec2 u_viewport;
uniform sampler2D u_atlas;
out vec4 out_color;
void main(){
    vec2 p=vec2(gl_FragCoord.x,u_viewport.y-gl_FragCoord.y);
    vec2 d=p-v_geom.xy;
    vec2 uv=vec2(v_xf.x*d.x+v_xf.y*d.y,-v_xf.y*d.x+v_xf.x*d.y)/(v_xf.zw*v_geom.zw)+.5;
    if(any(lessThan(uv,vec2(0.0)))||any(greaterThanEqual(uv,vec2(1.0))))discard;
    float coverage=1.0;
    if(v_meta.z>0.5){ivec2 ix=ivec2(v_atlas.xy)+min(ivec2(floor(uv*v_atlas.zw)),ivec2(v_atlas.zw)-1);coverage=texelFetch(u_atlas,ix,0).r;}
    vec4 color=v_s0;
    if(v_info.x>0.5){
        vec2 q=(p-v_box.xy)/v_box.zw-.5;
        float t=v_info.x<1.5?.5+dot(q,v_info.zw)/(abs(v_info.z)+abs(v_info.w)):2.0*length(q);
        t=clamp(t,0.0,1.0);if(v_meta.x!=0.0)t=fract(t+v_meta.x);
        if(v_info.y>3.5&&t>v_pos.z)color=mix(v_s2,v_s3,(t-v_pos.z)/(v_pos.w-v_pos.z));
        else if(v_info.y>2.5&&t>v_pos.y)color=mix(v_s1,v_s2,(t-v_pos.y)/(v_pos.z-v_pos.y));
        else color=mix(v_s0,v_s1,(t-v_pos.x)/(v_pos.y-v_pos.x));
    }
    out_color=color*(coverage*v_meta.y); // already premultiplied linear light
}
