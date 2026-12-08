function o(e){if(e===null||typeof e!="object")return;if(!Array.isArray(e))return e;let n={};for(let t of e)Object.assign(n,o(t));return n}export{o as flattenStyleObject};
