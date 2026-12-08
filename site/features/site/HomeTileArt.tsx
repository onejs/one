import { OneMark } from '~/features/brand/Logo'
import { BrandMark } from '~/features/icons/BrandMarks'

// small scenes for the home tiles: real code, modes and tools set on raised layers in a shallow 3d plane

export function DirectivesArt() {
  return (
    <div className="art-stage art-directives" aria-hidden="true">
      <div className="art-plane">
        <pre className="art-layer art-sheet art-sheet-back">
          <span className="bt-kw">async function</span> <span className="bt-fn">search</span>(q){' '}
          {'{\n  '}
          <span className="art-directive">'use background'</span>
          {'\n  '}
          <span className="bt-kw">return</span> index.<span className="bt-fn">match</span>(q)
          {'\n}'}
        </pre>
        <pre className="art-layer art-sheet art-sheet-front">
          <span className="art-directive">'use dom'</span>
          {'\n'}
          <span className="bt-kw">export default function</span> <span className="bt-fn">Notes</span>
          () {'{\n  '}
          <span className="bt-kw">return</span> {'<'}
          <span className="bt-fn">Editor</span>
          {' />\n}'}
        </pre>
      </div>
    </div>
  )
}

const MODES = [
  ['+ssg', 'Static', 'layers'],
  ['+ssr', 'Streamed', 'stream'],
  ['+spa', 'Client', 'window'],
  ['+api', 'Endpoint', 'braces'],
] as const

function ModeIcon({ kind }: { kind: (typeof MODES)[number][2] }) {
  return (
    <svg
      viewBox="0 0 16 16"
      fill="none"
      stroke="currentColor"
      strokeWidth="1.4"
      strokeLinecap="round"
      strokeLinejoin="round"
    >
      {kind === 'layers' && (
        <>
          <path d="M8 2.5 14 5.5 8 8.5 2 5.5Z" />
          <path d="m2 8.5 6 3 6-3" />
          <path d="m2 11 6 3 6-3" opacity="0.55" />
        </>
      )}
      {kind === 'stream' && (
        <>
          <path d="M2 4.5h12" />
          <path d="M2 8h8.5" />
          <path d="M2 11.5h5" />
          <path d="m11.5 9.5 2.5 2-2.5 2" />
        </>
      )}
      {kind === 'window' && (
        <>
          <rect x="1.8" y="2.8" width="12.4" height="10.4" rx="2" />
          <path d="M1.8 6h12.4" />
          <path d="M4 4.4h.01M5.6 4.4h.01" strokeWidth="1.6" />
        </>
      )}
      {kind === 'braces' && (
        <>
          <path d="M5.5 2.5c-1.6 0-2 .7-2 2v1.6c0 1-.5 1.6-1.5 1.9 1 .3 1.5.9 1.5 1.9v1.6c0 1.3.4 2 2 2" />
          <path d="M10.5 2.5c1.6 0 2 .7 2 2v1.6c0 1 .5 1.6 1.5 1.9-1 .3-1.5.9-1.5 1.9v1.6c0 1.3-.4 2-2 2" />
        </>
      )}
    </svg>
  )
}

export function RenderModesArt() {
  return (
    <div className="art-stage art-modes" aria-hidden="true">
      <div className="art-plane">
        <div className="art-layer art-source">
          <OneMark size={26} style={{ color: '#eab308' }} />
        </div>
        <svg className="art-wires" viewBox="0 0 100 100" preserveAspectRatio="none">
          {[12.5, 37.5, 62.5, 87.5].map((y) => (
            <path key={y} d={`M0 50 C 55 50, 45 ${y}, 100 ${y}`} vectorEffect="non-scaling-stroke" />
          ))}
        </svg>
        <ul className="art-modes-list">
          {MODES.map(([suffix, label, icon]) => (
            <li key={suffix} className="art-layer art-mode">
              <span className="art-mode-icon">
                <ModeIcon kind={icon} />
              </span>
              <code>{suffix}</code>
              <span className="art-mode-label">{label}</span>
            </li>
          ))}
        </ul>
      </div>
    </div>
  )
}

const AGENTS = ['claude', 'cursor', 'githubcopilot', 'googlegemini'] as const

const VERIFY = [
  ['build', 'web, ios'],
  ['test', 'passed'],
  ['audit', 'a11y'],
  ['theme', 'light, dark'],
] as const

export function AgentsArt() {
  return (
    <div className="art-stage art-agents" aria-hidden="true">
      <div className="art-plane">
        <div className="art-terminal">
          <div className="art-terminal-bar">
            <span />
            <span />
            <span />
          </div>
          <pre>
            <span className="art-t-green">$</span> <span className="art-t-yellow">one</span> verify
            {'\n'}
            {VERIFY.map(([step, result]) => (
              <span key={step}>
                <span className="art-t-green">✓</span> {step.padEnd(6)}{' '}
                <span className="art-t-cyan">{result}</span>
                {'\n'}
              </span>
            ))}
          </pre>
        </div>
        <div className="art-layer art-mcp">
          <BrandMark name="modelcontextprotocol" />
        </div>
        <ul className="art-agent-row">
          {AGENTS.map((name) => (
            <li key={name} className="art-layer art-agent">
              <BrandMark name={name} />
            </li>
          ))}
        </ul>
      </div>
    </div>
  )
}

const VERSIONS = ['1.4.3', '1.4.2', '1.4.1'] as const

export function UpdatesArt() {
  return (
    <div className="art-stage art-updates" aria-hidden="true">
      <div className="art-plane">
        {VERSIONS.map((version, index) => (
          <div key={version} className="art-layer art-version">
            <span className="art-version-icon">
              <OneMark size={18} style={{ color: '#eab308' }} />
            </span>
            <code>{version}</code>
            {index === 0 && (
              <svg className="art-version-signed" viewBox="0 0 16 16" fill="none" stroke="currentColor" strokeWidth="1.5" strokeLinecap="round" strokeLinejoin="round">
                <path d="M8 1.8 13 3.6v4c0 3.1-2.1 5.4-5 6.6-2.9-1.2-5-3.5-5-6.6v-4Z" />
                <path d="m5.6 8 1.7 1.7 3.2-3.4" />
              </svg>
            )}
          </div>
        ))}
        <div className="art-layer art-rollback">
          <svg viewBox="0 0 16 16" fill="none" stroke="currentColor" strokeWidth="1.5" strokeLinecap="round" strokeLinejoin="round">
            <path d="M3.5 6.5h6.2a3.3 3.3 0 0 1 0 6.6H6.5" />
            <path d="m6 4-2.5 2.5L6 9" />
          </svg>
        </div>
      </div>
    </div>
  )
}

const SCREENS = [
  ['android-menu', 'Material menu on Android'],
  ['ios-pickers', 'Segmented control and date pickers on iOS'],
  ['ios-actions', 'Switches, slider and stepper on iOS'],
] as const

export function ControlsArt() {
  return (
    <div className="art-stage art-controls">
      <div className="art-plane">
        {SCREENS.map(([name, alt]) => (
          <img key={name} className={`art-screen art-screen-${name}`} src={`/home/${name}.webp`} alt={alt} loading="lazy" />
        ))}
      </div>
    </div>
  )
}

export function MigrateArt() {
  return (
    <div className="art-stage art-migrate" aria-hidden="true">
      <div className="art-plane">
        <pre className="art-layer art-sheet art-sheet-back">
          <span className="art-sheet-mark art-sheet-mark-react">
            <BrandMark name="react" />
          </span>
          {'\n<'}
          <span className="bt-fn">View</span> style={'{'}s.card{'}>\n  <'}
          <span className="bt-fn">Text</span>
          {'>Hello</'}
          <span className="bt-fn">Text</span>
          {'>\n</'}
          <span className="bt-fn">View</span>
          {'>'}
        </pre>
        <span className="art-layer art-arrow">
          <svg viewBox="0 0 16 16" fill="none" stroke="currentColor" strokeWidth="1.6" strokeLinecap="round" strokeLinejoin="round">
            <path d="M3 8h10M9 4l4 4-4 4" />
          </svg>
        </span>
        <pre className="art-layer art-sheet art-sheet-front">
          <span className="art-sheet-mark">
            <OneMark size={16} style={{ color: '#eab308' }} />
          </span>
          {'\n<'}
          <span className="bt-fn">div</span> className=<span className="bt-str">"card"</span>
          {'>\n  <'}
          <span className="bt-fn">h2</span>
          {'>Hello</'}
          <span className="bt-fn">h2</span>
          {'>\n</'}
          <span className="bt-fn">div</span>
          {'>'}
        </pre>
      </div>
    </div>
  )
}
