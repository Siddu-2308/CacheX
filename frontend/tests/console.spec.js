import { test, expect } from '@playwright/test';
import fs from 'node:fs';
import path from 'node:path';
test.use({
  launchOptions: { executablePath: process.env.CHROMIUM_PATH || undefined },
  viewport: { width: 1440, height: 1000 },
});
test('navigate, inspect, transact, evict, measure and use the mobile console', async ({
  page,
}) => {
  // Route the built assets through Chromium even when the host forbids binding a port.
  await page.route('http://cachex.test/**', (route) => {
    const file = path.join(
      'dist',
      new URL(route.request().url()).pathname.replace(/^\/$/, '/index.html'),
    );
    return route.fulfill({ path: file });
  });
  page.on('dialog', (d) => d.accept());
  await page.goto('http://cachex.test/');
  await expect(page.getByRole('button', { name: 'app:region' })).toBeVisible();
  await page.screenshot({ path: '../docs/screenshots/overview.png' });
  await page.getByRole('link', { name: /Command terminal/ }).click();
  for (const cmd of ['MULTI', 'SET test ok', 'EXEC', 'GET test']) {
    await page.getByLabel('Command', { exact: true }).fill(cmd);
    await page.getByText('Execute ↵').click();
  }
  await expect(page.locator('pre').last()).toHaveText('ok');
  await page.getByRole('link', { name: /Algorithm visualizer/ }).click();
  await page.getByText('Insert key').click();
  await expect(page.getByText('Victim · A')).toBeVisible();
  await page.getByRole('link', { name: /Performance lab/ }).click();
  await page.getByText('Run workload').click();
  await expect(page.getByText(/hits\/misses/)).toBeVisible();
  await page.getByRole('link', { name: /Key explorer/ }).click();
  await page.setViewportSize({ width: 390, height: 844 });
  await page.getByLabel('Search keys').fill('test');
  await page.getByRole('button', { name: 'test', exact: true }).click();
  await expect(page.getByLabel('string value')).toHaveValue('ok');
  await page.getByRole('button', { name: 'Close' }).click();
  await page.getByLabel('Search keys').fill('');
  expect(
    await page.evaluate(() => document.documentElement.scrollWidth),
  ).toBeLessThanOrEqual(390);
  await page.screenshot({ path: '../docs/screenshots/mobile.png' });
});
