import { createHash } from 'node:crypto'
import { readFile } from 'node:fs/promises'
import { LAYOUT_KEYS } from '@one/runtime/core/style/layout-keys'
import { STYLE_ENTRIES } from '@one/runtime/core/style/schema-source'
import { NAMED_STYLE_FIELD, styleFieldId } from '@one/runtime/core/style/style-field-hash'
import { STYLE_SCHEMA } from '@one/runtime/core/style/style-schema'
import type { SootSimStyle } from '../../src/engine/types'

// every engine style key has a schema entry
void (STYLE_SCHEMA satisfies Record<keyof SootSimStyle, { kind: string }>)

function schemaFingerprint() {
  const fieldKeys = new Map<number, string>()
  for (const [key] of STYLE_ENTRIES) {
    const id = styleFieldId(key)
    if (id === NAMED_STYLE_FIELD || fieldKeys.has(id))
      throw new Error(`style key ${key} shares a record field with ${fieldKeys.get(id)}`)
    fieldKeys.set(id, key)
  }
  return createHash('sha256')
    .update(JSON.stringify(STYLE_ENTRIES))
    .digest()
    .readUInt32LE()
}

export function browserStyleSchema() {
  return {
    fields: STYLE_ENTRIES.map(([key]) => {
      if (key.includes(' ')) throw new Error(`invalid browser field delimiter in ${key}`)
      return key
    }).join(' '),
    enumLists: Object.fromEntries(
      STYLE_ENTRIES.flatMap(([key, field]) => {
        if (!('members' in field)) return []
        if (field.members.some((member) => member.includes('|')))
          throw new Error(`invalid browser enum delimiter in ${key}`)
        return [[key, field.members.join('|')]]
      }),
    ),
    fingerprint: schemaFingerprint(),
  }
}

// the C header naming each style schema field by the id the style record
// carries (a hash of its key), every field for name lookups, each enum field's member ordinals, and the
// schema fingerprint clients compare with peach_core_style_schema
export function styleFieldsHeader(): string {
  const lines = ['#pragma once', `#define PEACH_CLOSURE_SCHEMA ${schemaFingerprint()}u`]
  for (const [key, field] of STYLE_ENTRIES) {
    lines.push(`#define PEACH_FIELD_${key} ${styleFieldId(key)}u`)
    if (!('members' in field)) continue
    field.members.forEach((member, ordinal) => {
      lines.push(
        `#define PEACH_ENUM_${key}_${member.replaceAll(/[^A-Za-z0-9]/g, '_')} ${ordinal}u`,
      )
    })
    lines.push(`#define PEACH_ENUM_${key}_COUNT ${field.members.length}u`)
    lines.push(
      `#define PEACH_ENUM_${key}_NAMES {${field.members.map((member) => JSON.stringify(member)).join(', ')}}`,
    )
  }
  lines.push(
    '#define PEACH_CLOSURE_STYLE_FIELDS(X) ' +
      STYLE_ENTRIES.map(([key]) => `X(${key})`).join(' '),
  )
  lines.push(
    '#define PEACH_CLOSURE_STYLE_ENUMS(X) ' +
      STYLE_ENTRIES.filter(([, field]) => field.kind === 'enum')
        .map(([key]) => `X(${key})`)
        .join(' '),
  )
  lines.push(
    '#define PEACH_CLOSURE_STYLE_COLORS(X) ' +
      STYLE_ENTRIES.filter(([, field]) => field.kind === 'color')
        .map(([key]) => `X(${key})`)
        .join(' '),
  )
  return lines.join('\n') + '\n'
}

// the layout keys and their kinds as PEACH_LAYOUT_KEY(name, kind) lines
export function layoutKeysInclude(): string {
  return LAYOUT_KEYS.map(([key, kind]) => `PEACH_LAYOUT_KEY(${key}, ${kind})\n`).join('')
}

if (import.meta.main) {
  const schema = browserStyleSchema()
  await Bun.write(
    new URL('../../../one-runtime/src/core/style/schema.generated.ts', import.meta.url),
    '// generated from one-runtime/src/core/style/style_schema.json\n' +
      `export const fields = ${JSON.stringify(schema.fields)}\n` +
      `export const enumLists = ${JSON.stringify(schema.enumLists, null, 2)}\n` +
      `export const fingerprint = ${schema.fingerprint}\n`,
  )
  await Bun.write(
    new URL('../../native/core/style/peach_core_closure_fields.h', import.meta.url),
    styleFieldsHeader(),
  )
  const css = new URL('../../native/core/css/user-agent.css', import.meta.url)
  const { controlSelectionCss } =
    await import('../../../one-v3/src/style/controlSelection')
  const { compileStylesheetRecords } = await import('@one/runtime/core/web/pcss-compile')
  const sheets = [
    // html §15.3.3: the browser's own color for what the top layer shows
    ['kUserAgentCSS', controlSelectionCss + 'dialog, [popover] { color: CanvasText }'],
    ['kDesktopUserAgentCSS', await readFile(css, 'utf8')],
  ] satisfies [string, string][]
  const arrays = sheets.map(([name, source]) => {
    const rules = compileStylesheetRecords(source, schema.fingerprint)
    const rows = []
    for (let at = 0; at < rules.length; at += 32)
      rows.push('  ' + rules.subarray(at, at + 32).join(', ') + ',')
    return `static constexpr uint8_t ${name}[] = {\n${rows.join('\n')}\n};\n`
  })
  await Bun.write(
    new URL('peach_core_user_agent_css.h', css),
    '#pragma once\n\n#include <stdint.h>\n\n' + arrays.join('\n'),
  )
}
