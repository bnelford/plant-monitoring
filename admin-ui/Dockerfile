# Minimal, multi-arch image (python:slim is published for x86_64, arm64 and arm/v7)
FROM python:3.12-slim

WORKDIR /app

COPY requirements.txt .
RUN pip install --no-cache-dir -r requirements.txt

COPY app.py demo.py ./
COPY openapi.json .
COPY static ./static

EXPOSE 8080
CMD ["python", "app.py"]
