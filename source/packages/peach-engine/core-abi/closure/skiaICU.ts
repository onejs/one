import { readFileSync, writeFileSync } from 'node:fs'
import { join } from 'node:path'
import { packIOSICUData } from '../../scripts/canvaskit-text-data'

// objects built from these supply skia's icu data and lookup before its archive is
// searched, so an app links flutter's packed set in place of the full 10.9 MB table.
export function writeSkiaICUSources(skia: string, output: string) {
  const icu = join(skia, 'third_party/externals/icu')
  const data = packIOSICUData(readFileSync(join(icu, 'flutter/icudtl.dat')))
  const packed = join(output, 'skia-icu.dat')
  const assembly = join(output, 'skia-icu.s')
  writeFileSync(packed, data.bytes)
  writeFileSync(
    assembly,
    [
      '.const',
      '.p2align 4',
      '.private_extern _' + data.symbol,
      '_' + data.symbol + ':',
      '.incbin ' + JSON.stringify(packed),
      '.subsections_via_symbols',
      '',
    ].join('\n'),
  )
  const lookup = join(output, 'skia-icu-udata.cpp')
  const source = readFileSync(join(icu, 'source/common/udata.cpp'), 'utf8')
  const declaration = 'extern "C" const DataHeader U_DATA_API U_ICUDATA_ENTRY_POINT;'
  const item = 'pEntryData = checkDataItem(pHeader, isAcceptable'
  if (source.split(declaration).length !== 2 || source.split(item).length !== 2)
    throw new Error('Skia ICU common data lookup has changed')
  writeFileSync(
    lookup,
    source
      .replace(declaration, declaration + '\n#include "ios/skia-icu-item.inc"')
      .replace(
        item,
        `if (pCommonData->pHeader == &U_ICUDATA_ENTRY_POINT) {
                    pHeader = unpackSkiaICUItem(pHeader, length, *pErrorCode);
                    if (!pHeader) return nullptr;
                }
                ${item}`,
      ),
  )
  const lookupFlags = [
    // skia's archive has unversioned names; without this the linker keeps its own lookup,
    // which cannot read the packed items, and every text break fails
    '-DU_DISABLE_RENAMING=1',
    '-DU_COMMON_IMPLEMENTATION',
    '-DU_STATIC_IMPLEMENTATION',
    '-DU_ENABLE_DYLOAD=0',
    '-DU_I18N_IMPLEMENTATION',
    '-DU_USING_ICU_NAMESPACE=0',
    '-D_XOPEN_SOURCE=0',
    '-I' + import.meta.dir,
    '-I' + join(icu, 'source/common'),
    '-I' + join(icu, 'source/i18n'),
    '-I' + join(skia, 'third_party/externals/zlib'),
  ]
  return { assembly, lookup, lookupFlags }
}
