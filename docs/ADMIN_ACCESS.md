# PBX admin: sign-in, roles, tenant isolation

https://pbx.nadhivox.in is the admin console. Everyone signs in with an email and a password. Passwords are hashed with
Argon2id. The session cookie is HttpOnly, Secure and SameSite=Strict.

| Role | Sees and changes |
|---|---|
| Platform owner (`super_admin`) | every tenant (switcher in the top bar), tenants and their limits, every admin, platform settings (SIP log, voicemail SMTP, speech services, CRM webhook), the whole audit log |
| Tenant admin (`tenant_admin`) | their own tenant only: extensions, numbers, trunks, IVR, voicebots, voicemail, registrations, call records, webhooks, audit, and that tenant's admins |

## Isolation (enforced by the API, not the page)

- Every list is filtered to the caller's tenant. Asking for another tenant gets 403.
- Every change by id first checks that the row belongs to the caller's tenant. Another tenant's row answers 404, as if
  it did not exist, and is not changed.
- A tenant admin's extensions are always created on their tenant's SIP domain, so nobody can register as another
  tenant's user.
- A DID, or a trunk's provider address, already used by another tenant is refused (409). Inbound calls are routed by
  those, so sharing one would let a tenant take another tenant's calls.
- Voicebot speech URLs, quotas, tenants, platform admins and platform settings are platform-only.
- `admin/tests/test_tenant_isolation.py` (run it with `tests/run_admin_tests.sh`) checks all of the above against a
  real PostgreSQL.

## Accounts

- New admins get a temporary password. It is shown once to whoever created the account, and must be changed at the
  first sign-in.
- 8 wrong passwords lock the account for 15 minutes. Each address may try 20 sign-ins per 5 minutes.
- Disabling a tenant signs its admins out and stops them signing in.
- Every sign-in and every change goes to the audit log.

From the command line on the PBX host (prints a temporary password once):

    cd /opt/nadhivox-pbx/deploy
    docker compose exec admin python -m admin.manage create-superadmin owner@example.com "Platform Owner"
    docker compose exec admin python -m admin.manage reset-password owner@example.com

## Service token

`ADMIN_TOKEN` in `deploy/.env` (`Authorization: Bearer ...`) is for other NadhiVox services, such as webmail creating
extensions. It has platform reach and must never be typed into a browser.
