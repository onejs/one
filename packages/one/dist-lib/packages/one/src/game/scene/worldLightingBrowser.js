import e from"./world-lighting.wasm?url";function m(){return WebAssembly.compileStreaming(fetch(e))}export{m as load};
