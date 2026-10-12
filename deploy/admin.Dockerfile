FROM python:3.12-slim
WORKDIR /app
COPY admin/requirements.txt ./
RUN pip install --no-cache-dir -r requirements.txt && useradd -r -u 10001 sipgw
COPY admin/ ./admin/
COPY db/pbx_admin_auth.sql ./db/pbx_admin_auth.sql
USER sipgw
EXPOSE 8080
CMD ["uvicorn", "admin.app:app", "--host", "0.0.0.0", "--port", "8080", "--proxy-headers", "--forwarded-allow-ips", "*"]
