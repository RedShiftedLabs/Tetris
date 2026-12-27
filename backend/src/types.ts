export type OAuthProvider = "google" | "github" | "discord";

export interface Env {
  DB: D1Database;
  SAVE_STORAGE?: "d1" | "r2";
  SAVES_BUCKET?: R2Bucket;
  ROOM_DO?: DurableObjectNamespace;
  MATCHMAKER_DO?: DurableObjectNamespace;

  ENVIRONMENT: string;
  PUBLIC_CONTACT?: string;
  MOCK_OAUTH_ENABLED?: string;
  ALLOWED_ORIGINS?: string;

  JWT_SIGNING_KEY?: string;
  OPS_ADMIN_TOKEN?: string;

  DRIVE_TOKEN_KEY?: string;
  GOOGLE_CLIENT_ID?: string;
  GOOGLE_CLIENT_SECRET?: string;
  GITHUB_CLIENT_ID?: string;
  GITHUB_CLIENT_SECRET?: string;
  DISCORD_CLIENT_ID?: string;
  DISCORD_CLIENT_SECRET?: string;
}

export interface JwtClaims {
  sub: string;
  sid: string;
  did: string;
  iat: number;
  exp: number;
}

export interface AuthContext {
  userId: string;
  sessionId: string;
  deviceId: string;
  claims: JwtClaims;
}

export class HttpError extends Error {
  readonly status: number;
  readonly code: string;
  readonly headers?: Record<string, string>;

  constructor(
    status: number,
    code: string,
    message: string,
    headers?: Record<string, string>
  ) {
    super(message);
    this.name = "HttpError";
    this.status = status;
    this.code = code;
    this.headers = headers;
  }
}

export interface UserDto {
  id: string;
  handle: string;
  display_name: string;
  is_guest: boolean;
  linked_providers?: OAuthProvider[];
}

export interface DeviceDto {
  id: string;
  device_name: string;
  platform: string;
  last_seen_at?: number;
  revoked_at?: number | null;
  is_current?: boolean;
}
