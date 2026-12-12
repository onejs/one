import{Fe,N,Vn}from"/demos/tidekeep/c/4c5xrdhd.js";var v=`
@fragment fn linearOutput(in: Screen) -> @location(0) vec4f {
  let source = textureSampleLevel(scene, linearSampler, in.uv, 0.0);
  return vec4f(source.rgb * post.exposure + bloomAt(in.uv), source.a);
}

@fragment fn blit(in: Screen) -> @location(0) vec4f {
  return textureSampleLevel(scene, linearSampler, in.uv, 0.0);
}
`,w=class{constructor(e,i,t){this.device=e,this.post=i,this.sampleCount=t}targets=new Map;pipelines=new Map;assets(e,i){let t=[],h=this.device.limits.maxTextureDimension2D;for(let a of e){let r=Vn.get(a);if(!r)continue;let[o,p]=r.size??i,l=Math.min(h,Math.max(1,Math.round(o*r.scale))),n=Math.min(h,Math.max(1,Math.round(p*r.scale))),s=this.targets.get(a);(s?.width!==l||s.height!==n)&&(s=this.create(l,n,r),this.targets.set(a,s),Fe(a,s.bytes)),t.push({id:a,...s.native})}return t}evict(e){this.targets.delete(e)}dispose(){for(let e of this.targets.values())e.dispose()}create(e,i,{hdr:t,depth:h,mipmaps:a}){let r=t?N:"rgba8unorm",o=t?N:"rgba8unorm-srgb",p=a?1+Math.floor(Math.log2(Math.max(e,i))):1,l=t?8:4,n=this.pipelines.get(r);n||(n=this.post.createPipeline(r,t?"linearOutput":"composite",v),this.pipelines.set(r,n));let s=this.post.createTargets(e,i,this.sampleCount,n),m=this.device.createTexture({size:[e,i],format:r,mipLevelCount:p,viewFormats:t?[]:[o],usage:GPUTextureUsage.RENDER_ATTACHMENT|GPUTextureUsage.TEXTURE_BINDING}),c=[],g=s.bytes+e*i*l;if(p>1){let M=this.post.createPipeline(o,"blit",v,!0),d=m.createView({format:o,mipLevelCount:1});for(let u=1;u<p;u++){let f=m.createView({format:o,baseMipLevel:u,mipLevelCount:1});c.push({pipeline:M,bindings:this.post.filterGroup(d),target:f}),g+=Math.max(1,e>>u)*Math.max(1,i>>u)*l,d=f}}return{width:e,height:i,bytes:g,native:{...s.native,output:m.createView({mipLevelCount:1}),sample:m.createView({format:o}),mips:c,depthRetained:h,linear:t},dispose(){s.dispose(),m.destroy()}}}};export{w as RenderTargetGpu};
