function u(o,i){let t;try{let e=i(o.src);t=e,e.volume=o.volume??1,e.addListener("playbackStatusUpdate",r=>{(r.didJustFinish||r.error)&&e.remove()}),e.play()}catch{t?.remove()}}export{u as playSound};
