import * as ReactDOM from 'react-dom'
import { joinReactDOM } from '../../../one-v3/src/react-runtime/reactDOM'
import { connectReactDOM } from './react-client'

connectReactDOM((flush) => joinReactDOM(ReactDOM, flush))

export * from 'react-dom'
export { default } from 'react-dom'
