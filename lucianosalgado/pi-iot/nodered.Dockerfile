FROM nodered/node-red:latest

RUN npm install --no-audit --no-fund @flowfuse/node-red-dashboard@^1.37.0
