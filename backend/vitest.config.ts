import { defineWorkersConfig, readD1Migrations } from "@cloudflare/vitest-pool-workers/config";
import path from "node:path";

export default defineWorkersConfig(async () => {
  const migrationsPath = path.join(__dirname, "migrations");
  const migrations = await readD1Migrations(migrationsPath);

  return {
    test: {
      exclude: ["**/node_modules/**", "test/multiplayer.spec.ts"],
      poolOptions: {
        workers: {
          singleWorker: true,
          isolatedStorage: true,
          wrangler: {
            configPath: "./wrangler.toml",
          },
          miniflare: {
            // Optional legacy store only for migration and R2 adapter tests.
            r2Buckets: ["SAVES_BUCKET"],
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
