#!/usr/bin/env bash
set -euo pipefail

# Deploy admin UI to a remote Docker host and restart the container.
# Set DEPLOY_HOST (and optionally DEPLOY_DIR) in the environment or in a
# gitignored deploy.env — see deploy.env.example.

[ -f deploy.env ] && source deploy.env
: "${DEPLOY_HOST:?set DEPLOY_HOST (e.g. in deploy.env)}"
DEPLOY_DIR="${DEPLOY_DIR:-~/plant-admin}"

echo "Copying index.html to $DEPLOY_HOST..."
scp admin-ui/static/index.html "$DEPLOY_HOST:$DEPLOY_DIR/static/"

echo "Rebuilding and restarting Docker container..."
ssh "$DEPLOY_HOST" "cd $DEPLOY_DIR && docker compose build --no-cache && docker compose up -d"

echo "Done. Admin UI is at http://$DEPLOY_HOST:8088"
