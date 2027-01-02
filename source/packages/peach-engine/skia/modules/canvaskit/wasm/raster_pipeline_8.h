#if !defined(__wasm_simd128__)
#error "web only: the native Skia archive key does not read this folder"
#endif
// SkRasterPipeline_opts.h includes this inside each namespace it compiles, so it has no include guard.
    template <typename T> using V = Vec<8,T>;
    using F=V<float>; using I32=V<int32_t>; using U32=V<uint32_t>; using U64=V<uint64_t>; using U16=V<uint16_t>; using U8=V<uint8_t>;
    template <typename T> SI Vec<4,T> lo4(V<T> v) { return __builtin_shufflevector(v,v,0,1,2,3); }
    template <typename T> SI Vec<4,T> hi4(V<T> v) { return __builtin_shufflevector(v,v,4,5,6,7); }
    template <typename T> SI V<T> join4(Vec<4,T> a,Vec<4,T> b) { return __builtin_shufflevector(a,b,0,1,2,3,4,5,6,7); }
    SI F min(F a, F b) { return join4(wasm4::min(lo4(a),lo4(b)),wasm4::min(hi4(a),hi4(b))); }
    SI I32 min(I32 a, I32 b) { return join4(wasm4::min(lo4(a),lo4(b)),wasm4::min(hi4(a),hi4(b))); }
    SI U32 min(U32 a, U32 b) { return join4(wasm4::min(lo4(a),lo4(b)),wasm4::min(hi4(a),hi4(b))); }
    SI F max(F a, F b) { return join4(wasm4::max(lo4(a),lo4(b)),wasm4::max(hi4(a),hi4(b))); }
    SI I32 max(I32 a, I32 b) { return join4(wasm4::max(lo4(a),lo4(b)),wasm4::max(hi4(a),hi4(b))); }
    SI U32 max(U32 a, U32 b) { return join4(wasm4::max(lo4(a),lo4(b)),wasm4::max(hi4(a),hi4(b))); }
    SI F mad(F f,F m,F a) { return join4(wasm4::mad(lo4(f),lo4(m),lo4(a)),wasm4::mad(hi4(f),hi4(m),hi4(a))); }
    SI F nmad(F f,F m,F a) { return join4(wasm4::nmad(lo4(f),lo4(m),lo4(a)),wasm4::nmad(hi4(f),hi4(m),hi4(a))); }
    SI F abs_(F v) { return join4(wasm4::abs_(lo4(v)),wasm4::abs_(hi4(v))); }
    SI F rcp_approx(F v) { return join4(wasm4::rcp_approx(lo4(v)),wasm4::rcp_approx(hi4(v))); }
    SI F rcp_precise(F v) { return join4(wasm4::rcp_precise(lo4(v)),wasm4::rcp_precise(hi4(v))); }
    SI F rsqrt_approx(F v) { return join4(wasm4::rsqrt_approx(lo4(v)),wasm4::rsqrt_approx(hi4(v))); }
    SI F sqrt_(F v) { return join4(wasm4::sqrt_(lo4(v)),wasm4::sqrt_(hi4(v))); }
    SI F floor_(F v) { return join4(wasm4::floor_(lo4(v)),wasm4::floor_(hi4(v))); }
    SI F ceil_(F v) { return join4(wasm4::ceil_(lo4(v)),wasm4::ceil_(hi4(v))); }
    SI I32 abs_(I32 v) { return join4(wasm4::abs_(lo4(v)),wasm4::abs_(hi4(v))); }
    SI void div_fn(I32* dst,I32* src) { auto d0=lo4(*dst),d1=hi4(*dst),s0=lo4(*src),s1=hi4(*src); wasm4::div_fn(&d0,&s0); wasm4::div_fn(&d1,&s1); *dst=join4(d0,d1); }
    SI void div_fn(U32* dst,U32* src) { auto d0=lo4(*dst),d1=hi4(*dst),s0=lo4(*src),s1=hi4(*src); wasm4::div_fn(&d0,&s0); wasm4::div_fn(&d1,&s1); *dst=join4(d0,d1); }
    SI I32 iround(F v) { return join4(wasm4::iround(lo4(v)),wasm4::iround(hi4(v))); }
    SI U32 round(F v) { return join4(wasm4::round(lo4(v)),wasm4::round(hi4(v))); }
    SI U16 pack(U32 v) { return join4(wasm4::pack(lo4(v)),wasm4::pack(hi4(v))); }
    SI U8 pack(U16 v) { return join4(wasm4::pack(lo4(v)),wasm4::pack(hi4(v))); }
    SI bool any(I32 v) { return wasm4::any(lo4(v)) || wasm4::any(hi4(v)); }
    SI bool all(I32 v) { return wasm4::all(lo4(v)) && wasm4::all(hi4(v)); }
    SI F if_then_else(I32 c,F t,F e) { return join4(wasm4::if_then_else(lo4(c),lo4(t),lo4(e)),wasm4::if_then_else(hi4(c),hi4(t),hi4(e))); }
    SI I32 if_then_else(I32 c,I32 t,I32 e) { return join4(wasm4::if_then_else(lo4(c),lo4(t),lo4(e)),wasm4::if_then_else(hi4(c),hi4(t),hi4(e))); }
    SI wasm4::F rcp_precise(wasm4::F v) { return wasm4::rcp_precise(v); }
    template <typename T> SI V<T> gather(const T* p,U32 ix) { return V<T>{p[ix[0]],p[ix[1]],p[ix[2]],p[ix[3]],p[ix[4]],p[ix[5]],p[ix[6]],p[ix[7]]}; }
    template <typename T> SI V<T> gather_unaligned(const T* p,U32 ix) {
        typedef T __attribute__ ((aligned (1))) unaligned_t;
        const unaligned_t* u = static_cast<const unaligned_t*>(p);
        return V<T>{u[ix[0]],u[ix[1]],u[ix[2]],u[ix[3]],u[ix[4]],u[ix[5]],u[ix[6]],u[ix[7]]};
    }
    SI void scatter_masked(I32 src,int* dst,U32 ix,I32 mask) { I32 after=if_then_else(mask,src,gather(dst,ix)); for(int i=0;i<8;++i) dst[ix[i]]=after[i]; }
    SI void load2(const uint16_t* ptr,U16* r,U16* g) { wasm4::U16 r0,r1,g0,g1; wasm4::load2(ptr,&r0,&g0); wasm4::load2(ptr+8,&r1,&g1); *r=join4(r0,r1); *g=join4(g0,g1); }
    SI void store2(uint16_t* ptr,U16 r,U16 g) { wasm4::store2(ptr,lo4(r),lo4(g)); wasm4::store2(ptr+8,hi4(r),hi4(g)); }
    SI void load4(const uint16_t* ptr,U16* r,U16* g,U16* b,U16* a) { wasm4::U16 r0,r1,g0,g1,b0,b1,a0,a1; wasm4::load4(ptr,&r0,&g0,&b0,&a0); wasm4::load4(ptr+16,&r1,&g1,&b1,&a1); *r=join4(r0,r1); *g=join4(g0,g1); *b=join4(b0,b1); *a=join4(a0,a1); }
    SI void store4(uint16_t* ptr,U16 r,U16 g,U16 b,U16 a) { wasm4::store4(ptr,lo4(r),lo4(g),lo4(b),lo4(a)); wasm4::store4(ptr+16,hi4(r),hi4(g),hi4(b),hi4(a)); }
    SI void load4(const float* ptr,F* r,F* g,F* b,F* a) { wasm4::F r0,r1,g0,g1,b0,b1,a0,a1; wasm4::load4(ptr,&r0,&g0,&b0,&a0); wasm4::load4(ptr+16,&r1,&g1,&b1,&a1); *r=join4(r0,r1); *g=join4(g0,g1); *b=join4(b0,b1); *a=join4(a0,a1); }
    SI void store4(float* ptr,F r,F g,F b,F a) { wasm4::store4(ptr,lo4(r),lo4(g),lo4(b),lo4(a)); wasm4::store4(ptr+16,hi4(r),hi4(g),hi4(b),hi4(a)); }
