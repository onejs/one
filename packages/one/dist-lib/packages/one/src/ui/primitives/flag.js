import{useRef as n,useState as s}from"react";function o(){let e=n(!1),[r]=s(()=>({set:t=>{e.current=t},take:()=>{let t=e.current;return e.current=!1,t}}));return r}export{o as useFlag};
