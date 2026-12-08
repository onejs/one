var o=new WeakSet,t=e=>void o.add(e);function n(e){return typeof e=="object"&&e!==null&&o.has(e)}export{n as isValue,t as markValue};
