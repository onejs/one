#ifndef PEACH_CORE_BARCODE_FORMATS_H_
#define PEACH_CORE_BARCODE_FORMATS_H_
#define PEACH_BARCODE_FORMATS(M) \
  M("aztec", Aztec) \
  M("codabar", Codabar) \
  M("code_39", Code39) \
  M("code_93", Code93) \
  M("code_128", Code128) \
  M("data_matrix", DataMatrix) \
  M("ean_8", EAN8) \
  M("ean_13", EAN13) \
  M("itf", ITF) \
  M("pdf417", PDF417) \
  M("qr_code", QRCode) \
  M("upc_a", UPCA) \
  M("upc_e", UPCE)
namespace peach::services {
inline constexpr const char* kBarcodeFormats[] = {
#define PEACH_BARCODE_NAME(name, enumerator) name,
  PEACH_BARCODE_FORMATS(PEACH_BARCODE_NAME)
#undef PEACH_BARCODE_NAME
};
}
#endif
