import React from 'react';

export default function Panel({ title, side, children }: any) {
  return (
    <section className="panel">
      <header>
        <h2>{title}</h2>
        {side}
      </header>
      {children}
    </section>
  );
}
