var k=`registerProcessor('one-microphone', class extends AudioWorkletProcessor {
  blocks = []
  held = 0
  dropped = 0
  taken = true
  stopped = false
  constructor() {
    super()
    this.port.onmessage = ({ data }) => {
      if (data === 'taken') this.taken = true
      else {
        this.stopped = true
        this.send()
      }
    }
  }
  send() {
    const samples = new Float32Array(this.held)
    let at = 0
    for (const block of this.blocks) {
      samples.set(block, at)
      at += block.length
    }
    this.port.postMessage(
      { chunk: { samples, sampleRate, dropped: this.dropped }, last: this.stopped },
      [samples.buffer],
    )
    this.blocks = []
    this.held = this.dropped = 0
    this.taken = false
  }
  process([channels]) {
    if (this.stopped) return false
    if (!channels.length) return true
    const block = new Float32Array(channels[0].length)
    for (const channel of channels)
      for (let at = 0; at < block.length; at++) block[at] += channel[at] / channels.length
    // resampling can pass full scale
    for (let at = 0; at < block.length; at++) block[at] = Math.max(-1, Math.min(1, block[at]))
    this.blocks.push(block)
    this.held += block.length
    while (this.held > sampleRate * 2) {
      const lost = this.blocks.shift().length
      this.held -= lost
      this.dropped += lost
    }
    if (this.taken && this.held >= sampleRate / 20) this.send()
    return true
  }
})`;function m(u){let r={samples:new Float32Array(0),sampleRate:0,dropped:0},a=r,s,t,o,c=()=>{};async function l(){s?.getTracks().forEach(e=>e.stop()),await t?.close()}return{async start(e,i){s=await u();let h=URL.createObjectURL(new Blob([k],{type:"text/javascript"}));try{t=new AudioContext,await t.audioWorklet.addModule(h);let n=new AudioWorkletNode(t,"one-microphone");o=n.port,o.onmessage=({data:d})=>{if(a=d.chunk,d.last)return c();o?.postMessage("taken"),e()},t.createMediaStreamSource(s).connect(n).connect(t.destination),t.resume().catch(()=>{})}catch(n){throw await l(),n}finally{URL.revokeObjectURL(h)}let[p]=s.getAudioTracks();p.addEventListener("mute",()=>i("interrupted")),p.addEventListener("ended",()=>i("failed"))},read(){let e=a;return a=r,e},async stop(){await new Promise(e=>{c=e,o?.postMessage("stop"),setTimeout(e,200)}),await l()}}}export{m as microphoneSource};
