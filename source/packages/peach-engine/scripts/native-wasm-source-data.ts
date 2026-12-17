// exact upstream runtime data, used only after matching an owning artifact receipt.
import type { WasmSourceProtectionData } from './canvaskit-wasm-guard.ts'

export const builtInNativeWasmReceipt = '.vite/built-in-native-wasm.json'

// diagnostic locations verified against ZXing d6068bcebeb8fd9f0d35a99b00d202be86a14dbe.
const zxingSourcePaths = new Set([
  'src/ZXAlgorithms.h',
  'src/aztec/AZDecoder.cpp',
  'src/datamatrix/DMDecoder.cpp',
  'src/maxicode/MCDecoder.cpp',
  'src/oned/ODCode128Reader.cpp',
  'src/oned/ODCode39Reader.cpp',
  'src/oned/ODCode93Reader.cpp',
  'src/oned/ODDataBarExpandedBitDecoder.cpp',
  'src/oned/ODITFReader.cpp',
  'src/oned/ODMultiUPCEANReader.cpp',
  'src/pdf417/PDFDecoder.cpp',
  'src/pdf417/PDFScanningDecoder.cpp',
  'src/qrcode/QRCodecMode.cpp',
  'src/qrcode/QRDecoder.cpp',
])

// libc++abi diagnostics are from the pinned precompiled emsdk archive.
const libcxxabiSourcePaths = [
  '/emsdk/emscripten/system/lib/libcxxabi/src/cxa_demangle.cpp',
  '/emsdk/emscripten/system/lib/libcxxabi/src/demangle/ItaniumDemangle.h',
  '/emsdk/emscripten/system/lib/libcxxabi/src/demangle/Utility.h',
  '/emsdk/emscripten/system/lib/libcxxabi/src/fallback_malloc.cpp',
  '/emsdk/emscripten/system/lib/libcxxabi/src/private_typeinfo.cpp',
]

// diagnostics from the pinned FFmpeg 8.0.1 build.
const aacSourcePaths = new Set(
  `
libavcodec/aac/aacdec_usac.c
libavcodec/aaccoder.c
libavcodec/aacenc.c
libavcodec/aacsbr.c
libavcodec/aacsbr_template.c
libavcodec/audio_frame_queue.c
libavcodec/avcodec.c
libavcodec/bsf/vp9_superframe.c
libavcodec/bytestream.h
libavcodec/cbs.c
libavcodec/decode.c
libavcodec/encode.c
libavcodec/flacdec.c
libavcodec/flacenc.c
libavcodec/get_buffer.c
libavcodec/lpc.c
libavcodec/mpegaudiodec_template.c
libavcodec/options.c
libavcodec/packet.c
libavcodec/parser.c
libavcodec/put_bits.h
libavcodec/utils.c
libavcodec/vlc.c
libavformat/ac3dec.c
libavformat/apv.c
libavformat/avformat.c
libavformat/avio.c
libavformat/aviobuf.c
libavformat/demux.c
libavformat/hls.c
libavformat/iamf_parse.c
libavformat/iamf_reader.c
libavformat/iamf_writer.c
libavformat/mov.c
libavformat/movenc.c
libavformat/movenccenc.c
libavformat/mpegts.c
libavformat/mux.c
libavformat/options.c
libavformat/riffenc.c
libavformat/seek.c
libavformat/url.c
libavformat/vvc.c
libavutil/buffer.c
libavutil/channel_layout.c
libavutil/crc.c
libavutil/fifo.c
libavutil/hwcontext.c
libavutil/iamf.h
libavutil/imgutils.c
libavutil/mem.c
libavutil/opt.c
libavutil/tx.c
`
    .trim()
    .split('\n'),
)

// exact FFmpeg 7.1.2 archive members and the remapped emsdk val.h diagnostic.
const movieSourcePaths = new Set([
  ...libcxxabiSourcePaths,
  ...`
src/ffmpeg-7.1.2/libavcodec/bytestream.h
src/ffmpeg-7.1.2/libavcodec/put_bits.h
src/libavcodec/aac/aacdec_usac.c
src/libavcodec/aacsbr.c
src/libavcodec/aacsbr_template.c
src/libavcodec/aom_film_grain.c
src/libavcodec/avcodec.c
src/libavcodec/bsf/vp9_superframe.c
src/libavcodec/bytestream.h
src/libavcodec/decode.c
src/libavcodec/error_resilience.c
src/libavcodec/get_buffer.c
src/libavcodec/h2645_parse.c
src/libavcodec/h264_direct.c
src/libavcodec/h264_picture.c
src/libavcodec/h264_refs.c
src/libavcodec/h264_slice.c
src/libavcodec/h264dec.c
src/libavcodec/h264dsp.c
src/libavcodec/h264pred.c
src/libavcodec/hevc/hevcdec.c
src/libavcodec/hevc/refs.c
src/libavcodec/kbdwin.c
src/libavcodec/options.c
src/libavcodec/packet.c
src/libavcodec/parser.c
src/libavcodec/put_bits.h
src/libavcodec/utils.c
src/libavcodec/vlc.c
src/libavformat/avformat.c
src/libavformat/avio.c
src/libavformat/aviobuf.c
src/libavformat/demux.c
src/libavformat/iamf_parse.c
src/libavformat/iamf_reader.c
src/libavformat/iamf_writer.c
src/libavformat/mov.c
src/libavformat/movenc.c
src/libavformat/mux.c
src/libavformat/options.c
src/libavformat/seek.c
src/libavformat/vvc.c
src/libavutil/buffer.c
src/libavutil/channel_layout.c
src/libavutil/crc.c
src/libavutil/fifo.c
src/libavutil/hwcontext.c
src/libavutil/iamf.h
src/libavutil/imgutils.c
src/libavutil/mem.c
src/libavutil/opt.c
src/libavutil/random_seed.c
src/libavutil/slicethread.c
src/libavutil/tx.c
src/libavutil/video_enc_params.h
src/libswscale/alphablend.c
src/libswscale/output.c
src/libswscale/slice.c
src/libswscale/swscale.c
src/libswscale/swscale_internal.h
src/libswscale/swscale_unscaled.c
src/libswscale/utils.c
toolchain/sysroot/include/emscripten/val.h
`
    .trim()
    .split('\n'),
])

// printable numeric-table fragments from pinned emsdk c69d433 (4.0.7).
// source sha256 identities:
// gb18030.h: 5483eb15124a1eda15b61599ad0337703901ec405e470ace9432b551a0e6b78d
// jis0208.h: 108d33c3fab7a4f483b0c5de13a8c568c9cbb6e070aae0c03422cc3ba5732918
// revjis.h: 223a2df26987ad079f01bc70389ab2dd50c660935a03379585f813f19a0bc9e7
// d2fixed_full_table.h: b68007164e979c0cca68b19f52057065b412395d819c9900810e1729f1991726
// verified byte offsets:
// gb18030.h @19315, jis0208.h @5193, revjis.h @5681 and ryu/d2fixed_full_table.h
// @9120/@9602/@12854. hex keeps the complete strings unambiguous.
const numericData = [
  '4f3a5c64',
  '523a5c53677c7035724c',
  '3b282b563a5c',
  '533a5c32',
  '523a5c32',
  '523a5c3222',
].map((hex) => Buffer.from(hex, 'hex').toString('ascii'))

export const canvasKitSourceData: WasmSourceProtectionData = {
  dataStrings: new Set(numericData.slice(3)),
}

// the pdf side links libc's iconv and ryu tables and pdfium's embedded standard fonts:
// FoxitDingbats.cpp (sha256 ac6b1ad158b84801ae2a36667a95238657fb178e39416d6458350e2f01244eeb)
// line 802 holds the bytes 563a5c79686075.
export const canvasKitPdfSourceData: WasmSourceProtectionData = {
  dataStrings: new Set([
    ...numericData,
    Buffer.from('563a5c79686075', 'hex').toString('ascii'),
  ]),
}

export function nativeWasmSourceData(name: string): WasmSourceProtectionData {
  switch (name) {
    case 'barcode':
      return {
        dataStrings: new Set(numericData.slice(0, 2)),
        upstreamSourcePaths: zxingSourcePaths,
      }
    case 'camera-heic':
      return { upstreamSourcePaths: new Set(libcxxabiSourcePaths) }
    case 'camera-movie':
      return {
        dataStrings: new Set([...numericData.slice(0, 3), 'PeachPuff']),
        upstreamSourcePaths: movieSourcePaths,
      }
    case 'aac':
      return {
        dataStrings: new Set([...numericData, 'PeachPuff']),
        upstreamSourcePaths: aacSourcePaths,
      }
    case 'react-native-filament':
      // the wire JSI runtime's description(), as Hermes names itself HermesRuntime
      return {
        dataStrings: new Set(['PeachProxy']),
        upstreamSourcePaths: new Set(libcxxabiSourcePaths),
      }
    default:
      return {}
  }
}
