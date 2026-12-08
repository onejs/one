#ifndef PEACH_CORE_EMBED_CONTRACT_H_
#define PEACH_CORE_EMBED_CONTRACT_H_
#include "service_value.h"
namespace peach::services {
bool pdfPageRequest(const Value& value);
bool pdfContract(const Value& value, bool response, unsigned pageCount);
}
#endif
