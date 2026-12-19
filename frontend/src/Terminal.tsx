import React from 'react';
import { useState } from 'react';
import { terminalCommand } from './client';
import { words, commands } from './store';
import { display, latency } from './format';
import Panel from './Panel';
export default function Terminal() {
  const [line, setLine] = useState(''),
    [history, setHistory] = useState<[string, string, number][]>([]),
    [index, setIndex] = useState(0);
  return (
    <Panel title="Interactive shell" side={<small>RESP command syntax</small>}>
      <div className="shell">
        <div className="muted">
          Connected · Try TYPE queue:ingest or GET app:region
        </div>
        {history.map(([cmd, value, ms], i) => (
          <div key={i}>
            <b>› {cmd.split(/\s/, 1)[0]}</b>
            <code>{cmd.slice(cmd.split(/\s/, 1)[0].length)}</code>
            <pre>{value}</pre>
            <small>{latency(ms)}</small>
          </div>
        ))}
      </div>
      <form
        className="toolbar"
        onSubmit={async (e) => {
          e.preventDefault();
          if (!line.trim()) return;
          const start = performance.now();
          let result;
          try {
            const args = words(line);
            if (
              ['DEL', 'SET', 'MSET', 'EXPIRE'].includes(
                args[0].toUpperCase(),
              ) &&
              !confirm('Execute ' + line + '?')
            )
              return;
            result = display(await terminalCommand(args));
          } catch (e) {
            result = String(e);
          }
          setHistory([...history, [line, result, performance.now() - start]]);
          setIndex(history.length + 1);
          setLine('');
        }}
      >
        <b>›</b>
        <input
          aria-label="Command"
          list="commands"
          placeholder="Enter a command…"
          value={line}
          onChange={(e) => setLine(e.target.value)}
          onKeyDown={(e) => {
            if (e.key === 'ArrowUp' || e.key === 'ArrowDown') {
              e.preventDefault();
              let n = Math.min(
                history.length,
                Math.max(0, index + (e.key === 'ArrowUp' ? -1 : 1)),
              );
              setIndex(n);
              setLine(history[n]?.[0] || '');
            }
            if (e.key === 'Tab') {
              let m = commands.find((c) => c.startsWith(line.toUpperCase()));
              if (m) {
                e.preventDefault();
                setLine(m + ' ');
              }
            }
          }}
        />
        <datalist id="commands">
          {commands.map((x) => (
            <option key={x}>{x}</option>
          ))}
        </datalist>
        <button>Execute ↵</button>
      </form>
    </Panel>
  );
}
