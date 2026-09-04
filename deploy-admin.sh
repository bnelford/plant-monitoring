#!/usr/bin/env bash
set -euo pipefail

# Deploy admin UI to beelink and restart the Docker container.

echo "Copying index.html to beelink..."
scp admin-ui/static/index.html beelink-minipc-linux.local:~/plant-admin/static/

echo "Rebuilding and restarting Docker container..."
ssh beelink-minipc-linux.local "cd ~/plant-admin && docker compose build --no-cache && docker compose up -d"

echo "Done. Admin UI is at http://beelink-minipc-linux.local:8088"
