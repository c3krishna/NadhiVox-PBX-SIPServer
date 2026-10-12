"""Admin accounts from the command line (on the PBX host):

    docker compose exec admin python -m admin.manage create-superadmin owner@example.com "Platform Owner"
    docker compose exec admin python -m admin.manage reset-password owner@example.com
    docker compose exec admin python -m admin.manage reset-mfa owner@example.com     (lost authenticator)

Prints a temporary password once; it must be changed at the first sign-in.
"""
import sys

import psycopg2.errors

from admin import auth


def main(argv):
    if len(argv) == 2 and argv[0] == "reset-mfa":
        auth.migrate()
        with auth.db() as c, c.cursor() as cur:
            cur.execute("SELECT user_id FROM pbx_admin_user WHERE lower(email)=%s", (argv[1].strip().lower(),))
            row = cur.fetchone()
            if not row:
                print(f"{argv[1]}: no such admin", file=sys.stderr)
                return 1
            auth.mfa_reset(cur, row[0])
            cur.execute("INSERT INTO pbx_admin_audit (actor, role, action, target) VALUES ('console', 'service', 'user.reset_mfa', %s)", (argv[1],))
            c.commit()
        print(f"two-step sign-in reset for {argv[1]}: set it up again at the next sign-in")
        return 0
    if len(argv) < 2 or argv[0] not in ("create-superadmin", "reset-password"):
        print(__doc__)
        return 2
    auth.migrate()
    email = argv[1].strip().lower()
    temp = auth.new_temporary_password()
    with auth.db() as c, c.cursor() as cur:
        if argv[0] == "create-superadmin":
            try:
                cur.execute("""INSERT INTO pbx_admin_user (email, name, role, password_hash, must_change_password)
                               VALUES (%s, %s, 'super_admin', %s, TRUE)""",
                            (email, argv[2] if len(argv) > 2 else "", auth.hash_password(temp)))
            except psycopg2.errors.UniqueViolation:
                print(f"{email} already exists - use reset-password", file=sys.stderr)
                return 1
        else:
            cur.execute("""UPDATE pbx_admin_user SET password_hash=%s, must_change_password=TRUE, failed_logins=0,
                           locked_until=NULL, enabled=TRUE WHERE lower(email)=%s""", (auth.hash_password(temp), email))
            if cur.rowcount != 1:
                print(f"{email}: no such admin", file=sys.stderr)
                return 1
            cur.execute("DELETE FROM pbx_admin_session WHERE user_id IN (SELECT user_id FROM pbx_admin_user WHERE lower(email)=%s)", (email,))
        cur.execute("""INSERT INTO pbx_admin_audit (actor, role, action, target) VALUES ('console', 'service', %s, %s)""",
                    ("user." + argv[0], email))
        c.commit()
    print(f"email:    {email}\npassword: {temp}\n(temporary - change it at the first sign-in)")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
