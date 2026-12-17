export const fmt = (n: number) =>
  Number(n).toLocaleString(undefined, { maximumFractionDigits: 2 });
export const latency = (n: number) => n.toFixed(2) + ' ms';
export const display = (v: any) =>
  typeof v === 'string' ? v : JSON.stringify(v, null, 2);
