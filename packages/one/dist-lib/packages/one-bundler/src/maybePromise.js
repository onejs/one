function e(o){return o!==null&&(typeof o=="object"||typeof o=="function")&&"then"in o&&typeof o.then=="function"}function i(o,n){return e(o)?o.then(n):n(o)}export{i as mapMaybePromise};
