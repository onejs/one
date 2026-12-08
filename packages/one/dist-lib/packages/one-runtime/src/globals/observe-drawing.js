var t=1;function s(i,n){let e=t++,o=i.map(r=>"subscribe"in r?r.subscribe(n):(r.addListener(e,n),()=>r.removeListener(e)));return()=>{for(let r of o)r()}}export{s as observeDrawing};
