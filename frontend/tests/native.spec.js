import { randomUUID } from 'node:crypto';
import { test, expect } from '@playwright/test';

const url = process.env.CACHEX_TEST_URL;
test.use({
  launchOptions: { executablePath: process.env.CHROMIUM_PATH || undefined },
});

test('create, read and delete a key on the native server', async ({ page, request }) => {
  test.skip(!url, 'Set CACHEX_TEST_URL to the running native console URL');
  const key = 'test:console:' + randomUUID();
  async function command(args) {
    const response = await request.post(new URL('/api/command', url).href, {
      headers: { 'X-CacheX': 'console' },
      data: args,
    });
    expect(response.ok()).toBeTruthy();
    return response.json();
  }

  page.on('dialog', (dialog) => dialog.accept());
  try {
    await page.goto(url);
    await expect(page.getByText('Native server', { exact: true })).toBeVisible();
    await page.getByRole('link', { name: /Key explorer/ }).click();
    await page.getByRole('button', { name: /Create key/ }).click();
    const editor = page.getByRole('dialog');
    await editor.getByLabel('Name', { exact: true }).fill(key);
    await editor.getByLabel('string value').fill('saved through the dashboard');
    await editor.getByRole('button', { name: 'Save' }).click();
    await expect(editor).toBeHidden();
    expect(await command(['GET', key])).toBe('saved through the dashboard');

    await page.reload();
    await page.getByLabel('Search keys').fill(key);
    const row = page.getByRole('button', { name: key, exact: true });
    await row.click();
    await expect(editor.getByLabel('string value')).toHaveValue('saved through the dashboard');
    await editor.getByRole('button', { name: 'Delete' }).click();
    await expect(editor).toBeHidden();
    await expect(row).toHaveCount(0);
    expect(await command(['GET', key])).toBeNull();
  } finally {
    await command(['DEL', key]);
  }
});
