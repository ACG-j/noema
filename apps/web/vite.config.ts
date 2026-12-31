import { readFileSync } from "node:fs";
import { defineConfig } from "vite";

const apiHost = process.env.HUB_API_HOST ?? "127.0.0.1";
const apiPort = process.env.HUB_API_PORT ?? "8787";
const pkgVersion = JSON.parse(readFileSync(new URL("./package.json", import.meta.url), "utf8")).version as string;
const appVersion = process.env.NOEMA_VERSION || pkgVersion;

export default defineConfig({
  define: {
    __APP_VERSION__: JSON.stringify(appVersion),
  },
  server: {
    port: 5173,
    proxy: {
      "/api": {
        target: `http://${apiHost}:${apiPort}`,
        changeOrigin: true,
        ws: true,
      },
      "/ws": {
        target: `ws://${apiHost}:${apiPort}`,
        ws: true,
      },
    },
  },
  build: {
    outDir: "dist",
    emptyOutDir: true,
  },
});
