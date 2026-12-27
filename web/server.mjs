import { spawn } from "node:child_process";
import { access, readFile } from "node:fs/promises";
import { constants } from "node:fs";
import { createServer } from "node:http";
import path from "node:path";
import { fileURLToPath } from "node:url";

const webRoot = path.dirname(fileURLToPath(import.meta.url));
const maxRequestBytes = 16 * 1024;
const maxResponseBytes = 64 * 1024 * 1024;

function parseArguments(args) {
  const result = { backer: "", port: 8787 };
  for (let index = 0; index < args.length; index += 1) {
    if (args[index] === "--backer" && args[index + 1]) {
      result.backer = path.resolve(args[++index]);
    } else if (args[index] === "--port" && args[index + 1]) {
      result.port = Number(args[++index]);
    } else {
      throw new Error(`Unknown or incomplete option: ${args[index]}`);
    }
  }

  if (!result.backer) {
    throw new Error("Usage: node web/server.mjs --backer <path-to-backer> [--port 8787]");
  }
  if (!Number.isInteger(result.port) || result.port < 1 || result.port > 65535) {
    throw new Error("Port must be an integer from 1 to 65535");
  }

  return result;
}

function sendJson(response, status, value) {
  response.writeHead(status, {
    "Content-Type": "application/json; charset=utf-8",
    "Cache-Control": "no-store",
    "X-Content-Type-Options": "nosniff",
    "Content-Security-Policy": "default-src 'none'; frame-ancestors 'none'",
  });
  response.end(JSON.stringify(value));
}

async function readJsonBody(request) {
  if (!request.headers["content-type"]?.startsWith("application/json")) {
    throw new Error("Content-Type must be application/json");
  }

  const chunks = [];
  let size = 0;
  for await (const chunk of request) {
    size += chunk.length;
    if (size > maxRequestBytes) {
      const error = new Error("Request body is too large");
      error.statusCode = 413;
      throw error;
    }
    chunks.push(chunk);
  }

  try {
    return JSON.parse(Buffer.concat(chunks).toString("utf8"));
  } catch {
    throw new Error("Request body must contain valid JSON");
  }
}

function validatePath(value, name) {
  if (typeof value !== "string" || value.length === 0 || value.length > 4096 || value.includes("\0")) {
    throw new Error(`${name} must be a non-empty filesystem path no longer than 4096 characters`);
  }
  return value;
}

function runBacker(executable, args) {
  return new Promise((resolve, reject) => {
    const child = spawn(executable, args, { stdio: ["ignore", "pipe", "pipe"] });
    const stdout = [];
    const stderr = [];
    let outputSize = 0;
    let settled = false;

    const fail = (error) => {
      if (!settled) {
        settled = true;
        reject(error);
      }
    };

    child.stdout.on("data", (chunk) => {
      outputSize += chunk.length;
      if (outputSize > maxResponseBytes) {
        child.kill("SIGTERM");
        fail(new Error("Comparison report exceeded the 64 MiB response limit"));
        return;
      }
      stdout.push(chunk);
    });
    child.stderr.on("data", (chunk) => stderr.push(chunk));
    child.on("error", fail);
    child.on("close", (code) => {
      if (settled) {
        return;
      }
      settled = true;
      if (code !== 0) {
        reject(new Error(Buffer.concat(stderr).toString("utf8").trim() || `backer exited with status ${code}`));
        return;
      }

      try {
        resolve(JSON.parse(Buffer.concat(stdout).toString("utf8")));
      } catch {
        reject(new Error("backer returned invalid JSON"));
      }
    });
  });
}

function sendPage(response, body, contentType) {
  response.writeHead(200, {
    "Content-Type": contentType,
    "Cache-Control": "no-store",
    "X-Content-Type-Options": "nosniff",
    "Referrer-Policy": "no-referrer",
    "Content-Security-Policy": "default-src 'self'; connect-src 'self'; style-src 'self'; script-src 'self'; base-uri 'none'; frame-ancestors 'none'",
  });
  response.end(body);
}

const staticFiles = new Map([
  ["/", ["index.html", "text/html; charset=utf-8"]],
  ["/app.js", ["app.js", "text/javascript; charset=utf-8"]],
  ["/styles.css", ["styles.css", "text/css; charset=utf-8"]],
]);

async function handleRequest(request, response, executable, port) {
  if (request.headers.host !== `127.0.0.1:${port}`) {
    sendJson(response, 421, { error: "Use the local Backer web address shown at startup" });
    return;
  }

  const url = new URL(request.url, `http://127.0.0.1:${port}`);
  const staticFile = staticFiles.get(url.pathname);
  if (request.method === "GET" && staticFile) {
    const body = await readFile(path.join(webRoot, staticFile[0]));
    sendPage(response, body, staticFile[1]);
    return;
  }

  if (request.method !== "POST" ||
      !["/api/scan", "/api/compare"].includes(url.pathname)) {
    sendJson(response, 404, { error: "Not found" });
    return;
  }

  const origin = request.headers.origin;
  if (origin && origin !== `http://127.0.0.1:${port}`) {
    sendJson(response, 403, { error: "Cross-origin requests are not allowed" });
    return;
  }

  try {
    const body = await readJsonBody(request);
    if (body === null || typeof body !== "object" || Array.isArray(body)) {
      throw new Error("Request body must be a JSON object");
    }

    let result;
    if (url.pathname === "/api/scan") {
      const root = validatePath(body.root, "root");
      result = await runBacker(executable, ["scan-backups", "--source", root]);
    } else {
      const candidate = validatePath(body.candidate, "candidate");
      const keeper = validatePath(body.keeper, "keeper");
      result = await runBacker(executable, ["compare", "--candidate", candidate, "--keeper", keeper]);
    }
    sendJson(response, 200, result);
  } catch (error) {
    sendJson(response, error.statusCode ?? 400, { error: error.message });
  }
}

async function main() {
  const options = parseArguments(process.argv.slice(2));
  await access(options.backer, constants.X_OK);

  const server = createServer((request, response) => {
    handleRequest(request, response, options.backer, options.port).catch((error) => {
      console.error(error);
      if (!response.headersSent) {
        sendJson(response, 500, { error: "The web server encountered an internal error" });
      } else {
        response.destroy(error);
      }
    });
  });

  server.listen(options.port, "127.0.0.1", () => {
    console.log(`Backer web UI: http://127.0.0.1:${options.port}/`);
  });
}

main().catch((error) => {
  console.error(error.message);
  process.exitCode = 1;
});
