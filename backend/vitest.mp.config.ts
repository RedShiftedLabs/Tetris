import { defineWorkersConfig, readD1Migrations } from "@cloudflare/vitest-pool-workers/config";
import path from "node:path";

export default defineWorkersConfig(async () => {
  const migrationsPath = path.join(__dirname, "migrations");
  const migrations = await readD1Migrations(migrationsPath);

  return {
    test: {
      include: ["test/multiplayer.spec.ts"],
      testTimeout: 15000,
      poolOptions: {
        workers: {
          singleWorker: true,
          // SQLite-backed Durable Objects with WebSocket hibernation leave .sqlite-shm
          // handles open during Miniflare isolatedStorage frame pops in vitest-pool-workers 0.8.
          isolatedStorage: false,
          wrangler: {
            configPath: "./wrangler.toml",
          },
          miniflare: {
            bindings: {
              TEST_MIGRATIONS: migrations,
              JWT_SIGNING_KEY: "test-only-hmac-signing-key-32-bytes-minimum!",
              MOCK_OAUTH_ENABLED: "true",
              ENVIRONMENT: "test",
            },
          },
        },
      },
    },
  };
});
