import e from"./world-animation.wasm?url";function m(){return WebAssembly.compileStreaming(fetch(e))}export{m as load};
