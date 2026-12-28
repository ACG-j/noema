import { defineConfig } from "vite";

const apiHost = process.env.HUB_API_HOST ?? "127.0.0.1";
const apiPort = process.env.HUB_API_PORT ?? "8787";

export default defineConfig({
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
