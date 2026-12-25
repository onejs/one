import * as ReactDOM from 'react-dom'
import { joinReactDOM } from '../../../one-v3/src/react-runtime/reactDOM'
import { connectReactDOM } from './react-client'

// this stands outside one-v3/src, whose modules a release build drops where nothing uses what they export.
// an app inside a Peach host takes ./react-client from the host, which can be older than this
const connect: typeof connectReactDOM | undefined = connectReactDOM
connect?.((flush) => joinReactDOM(ReactDOM, flush))

export * from 'react-dom'
export { default } from 'react-dom'
