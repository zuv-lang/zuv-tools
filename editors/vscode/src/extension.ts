import {
    workspace,
    ExtensionContext,
    window
} from 'vscode';

import {
    LanguageClient,
    LanguageClientOptions,
    Executable
} from 'vscode-languageclient/node';

import * as fs from 'fs';
import * as os from 'os';
import * as path from 'path';
import * as https from 'https';
import { execFileSync } from 'child_process';

let client: LanguageClient;

const GITHUB_RELEASE_BASE =
    'https://github.com/zuv-lang/zuv-tools/releases/download';

const GITHUB_LATEST_RELEASE_BASE =
    'https://github.com/zuv-lang/zuv-tools/releases/latest/download';

const GITHUB_LATEST_RELEASE_API =
    'https://api.github.com/repos/zuv-lang/zuv-tools/releases/latest';

const VERSION_FILE_NAME = 'zuv-lsp.version';
const API_TIMEOUT_MS = 5000;
const MAX_REDIRECTS = 5;

interface PlatformInfo {
    asset: string;
    binary: string;
}

interface ReleaseInfo {
    tag: string;
    url: string;
}

interface DownloadResult {
    finalUrl: string;
    detectedTag: string | null;
}

class HttpStatusError extends Error {
    constructor(
        public readonly statusCode: number,
        url: string
    ) {
        super(`Download failed with HTTP ${statusCode} (${url})`);
    }
}

function getZuvBinDirectory(): string {
    return path.join(
        os.homedir(),
        'zuv',
        'bin'
    );
}

function getPlatformInfo(): PlatformInfo {
    if (
        process.platform === 'win32' &&
        process.arch === 'x64'
    ) {
        return {
            asset: 'zuv-lsp-windows-x64.zip',
            binary: 'zuv-lsp.exe'
        };
    }

    if (
        process.platform === 'linux' &&
        process.arch === 'x64'
    ) {
        return {
            asset: 'zuv-lsp-linux-x64.tar.gz',
            binary: 'zuv-lsp'
        };
    }

    if (
        process.platform === 'darwin' &&
        process.arch === 'arm64'
    ) {
        return {
            asset: 'zuv-lsp-macos-arm64.tar.gz',
            binary: 'zuv-lsp'
        };
    }

    throw new Error(
        `Unsupported Zuv platform: ${process.platform}-${process.arch}`
    );
}

function getZuvVersion(
    context: ExtensionContext
): string {
    const version =
        context.extension.packageJSON.version;

    if (
        typeof version !== 'string' ||
        version.length === 0
    ) {
        throw new Error(
            'Unable to determine Zuv extension version.'
        );
    }

    return version;
}

function parseVersion(version: string): number[] | null {
    const cleaned = version
        .trim()
        .replace(/^v/i, '')
        .split(/[-+]/)[0];

    if (!/^\d+(\.\d+)*$/.test(cleaned)) {
        return null;
    }

    return cleaned.split('.').map(part => Number(part));
}

function compareVersions(a: string, b: string): number {
    const pa = parseVersion(a);
    const pb = parseVersion(b);

    if (!pa || !pb) {
        return 0;
    }

    const len = Math.max(pa.length, pb.length);

    for (let i = 0; i < len; i++) {
        const va = pa[i] ?? 0;
        const vb = pb[i] ?? 0;

        if (va !== vb) {
            return va - vb;
        }
    }

    return 0;
}

function extractTagFromUrl(url: string): string | null {
    const match = url.match(/\/releases\/download\/([^/]+)\//);
    return match ? decodeURIComponent(match[1]) : null;
}

function readInstalledVersion(versionFile: string): string | null {
    try {
        const raw = fs.readFileSync(versionFile, 'utf8').trim();
        return raw.length > 0 ? raw : null;
    } catch {
        return null;
    }
}

function writeInstalledVersion(
    versionFile: string,
    version: string
): void {
    fs.writeFileSync(versionFile, `${version}\n`, 'utf8');
}

function fetchLatestRelease(
    assetName: string,
    url: string = GITHUB_LATEST_RELEASE_API,
    redirectsLeft: number = MAX_REDIRECTS
): Promise<ReleaseInfo | null> {
    return new Promise(resolve => {
        const request = https.get(
            url,
            {
                headers: {
                    'User-Agent': 'vscode-zuv',
                    'Accept': 'application/vnd.github+json'
                },
                timeout: API_TIMEOUT_MS
            },
            response => {
                if (
                    response.statusCode &&
                    response.statusCode >= 300 &&
                    response.statusCode < 400 &&
                    response.headers.location &&
                    redirectsLeft > 0
                ) {
                    response.resume();

                    fetchLatestRelease(
                        assetName,
                        response.headers.location,
                        redirectsLeft - 1
                    )
                        .then(resolve)
                        .catch(() => resolve(null));

                    return;
                }

                if (response.statusCode !== 200) {
                    response.resume();
                    resolve(null);
                    return;
                }

                const chunks: Buffer[] = [];

                response.on('data', chunk => {
                    chunks.push(
                        Buffer.isBuffer(chunk)
                            ? chunk
                            : Buffer.from(chunk)
                    );
                });

                response.on('end', () => {
                    try {
                        const data = JSON.parse(
                            Buffer.concat(chunks).toString('utf8')
                        ) as {
                            tag_name?: unknown;
                            assets?: Array<{
                                name?: unknown;
                                browser_download_url?: unknown;
                            }>;
                        };

                        if (
                            typeof data.tag_name !== 'string' ||
                            !Array.isArray(data.assets)
                        ) {
                            resolve(null);
                            return;
                        }

                        const asset = data.assets.find(
                            entry =>
                                entry.name === assetName &&
                                typeof entry.browser_download_url === 'string'
                        );

                        if (
                            !asset ||
                            typeof asset.browser_download_url !== 'string'
                        ) {
                            resolve(null);
                            return;
                        }

                        resolve({
                            tag: data.tag_name,
                            url: asset.browser_download_url
                        });
                    } catch {
                        resolve(null);
                    }
                });

                response.on('error', () => resolve(null));
            }
        );

        request.on('timeout', () => {
            request.destroy();
            resolve(null);
        });

        request.on('error', () => resolve(null));
    });
}

function downloadFile(
    url: string,
    destination: string,
    redirectsLeft: number = MAX_REDIRECTS,
    detectedTag: string | null = null
): Promise<DownloadResult> {
    const currentTag = detectedTag ?? extractTagFromUrl(url);

    return new Promise((resolve, reject) => {
        const request = https.get(
            url,
            {
                headers: {
                    'User-Agent': 'vscode-zuv'
                }
            },
            response => {
                /*
                 * GitHub releases redirect to the actual
                 * asset location. Follow redirects and keep
                 * the resolved release tag from intermediate URLs.
                 */
                if (
                    response.statusCode &&
                    response.statusCode >= 300 &&
                    response.statusCode < 400 &&
                    response.headers.location
                ) {
                    response.resume();

                    if (redirectsLeft <= 0) {
                        reject(new Error(`Too many redirects downloading ${url}`));
                        return;
                    }

                    downloadFile(
                        response.headers.location,
                        destination,
                        redirectsLeft - 1,
                        currentTag
                    )
                        .then(resolve)
                        .catch(reject);

                    return;
                }

                if (response.statusCode !== 200) {
                    response.resume();

                    reject(
                        new HttpStatusError(
                            response.statusCode ?? 0,
                            url
                        )
                    );

                    return;
                }

                const file =
                    fs.createWriteStream(destination);

                response.pipe(file);

                response.on('error', error => {
                    file.close();
                    fs.rmSync(destination, { force: true });
                    reject(error);
                });

                file.on('finish', () => {
                    file.close();
                    resolve({
                        finalUrl: url,
                        detectedTag: currentTag
                    });
                });

                file.on('error', error => {
                    file.close();
                    fs.rmSync(destination, { force: true });

                    reject(error);
                });
            }
        );

        request.on('error', error => {
            fs.rmSync(destination, { force: true });
            reject(error);
        });
    });
}

function extractArchive(
    archive: string,
    destination: string
): void {
    if (process.platform === 'win32') {
        /*
         * Windows:
         * Extract .zip using PowerShell.
         */
        execFileSync(
            'powershell.exe',
            [
                '-NoProfile',
                '-NonInteractive',
                '-Command',
                `Expand-Archive -LiteralPath '${archive}' -DestinationPath '${destination}' -Force`
            ],
            {
                stdio: 'ignore'
            }
        );

        return;
    }

    /*
     * Linux / macOS:
     * Extract .tar.gz using tar.
     */
    execFileSync(
        'tar',
        [
            '-xzf',
            archive,
            '-C',
            destination
        ],
        {
            stdio: 'ignore'
        }
    );
}

async function downloadAndInstall(
    urls: string[],
    archivePath: string,
    binDirectory: string,
    serverPath: string,
    versionFile: string,
    expectedTag: string | null,
    title: string
): Promise<void> {
    await window.withProgress(
        {
            location: {
                viewId: 'zuv'
            },
            title
        },
        async () => {
            /*
             * Create:
             *
             * Windows:
             * C:\Users\<user>\zuv\bin
             *
             * Linux:
             * /home/<user>/zuv/bin
             *
             * macOS:
             * /Users/<user>/zuv/bin
             */
            fs.mkdirSync(
                binDirectory,
                {
                    recursive: true
                }
            );

            try {
                let result: DownloadResult | null = null;

                for (let i = 0; i < urls.length; i++) {
                    try {
                        result = await downloadFile(
                            urls[i],
                            archivePath
                        );
                        break;
                    } catch (error) {
                        const canFallback =
                            i < urls.length - 1 &&
                            error instanceof HttpStatusError &&
                            error.statusCode === 404;

                        if (!canFallback) {
                            throw error;
                        }
                    }
                }

                if (!result) {
                    throw new Error('No release download URL succeeded.');
                }

                extractArchive(
                    archivePath,
                    binDirectory
                );

                if (!fs.existsSync(serverPath)) {
                    throw new Error(
                        `Zuv Language Server was not found after installation: ${serverPath}`
                    );
                }

                if (process.platform !== 'win32') {
                    fs.chmodSync(
                        serverPath,
                        0o755
                    );
                }

                const resolvedTag =
                    expectedTag ?? result.detectedTag;

                if (resolvedTag) {
                    writeInstalledVersion(
                        versionFile,
                        resolvedTag
                    );
                }
            } finally {
                fs.rmSync(
                    archivePath,
                    {
                        force: true
                    }
                );
            }
        }
    );
}

async function getLanguageServer(
    context: ExtensionContext
): Promise<string> {
    const binDirectory =
        getZuvBinDirectory();

    const platform =
        getPlatformInfo();

    const serverPath =
        path.join(
            binDirectory,
            platform.binary
        );

    const versionFile =
        path.join(
            binDirectory,
            VERSION_FILE_NAME
        );

    const archivePath =
        path.join(
            binDirectory,
            platform.asset
        );

    const latestRelease =
        await fetchLatestRelease(platform.asset);

    if (fs.existsSync(serverPath)) {
        const installedVersion =
            readInstalledVersion(versionFile);

        const shouldUpdate =
            latestRelease !== null &&
            (
                installedVersion === null ||
                compareVersions(
                    latestRelease.tag,
                    installedVersion
                ) > 0
            );

        if (shouldUpdate && latestRelease) {
            try {
                await downloadAndInstall(
                    [latestRelease.url],
                    archivePath,
                    binDirectory,
                    serverPath,
                    versionFile,
                    latestRelease.tag,
                    `Updating Zuv Language Server to ${latestRelease.tag}...`
                );
            } catch (error) {
                const message =
                    error instanceof Error
                        ? error.message
                        : String(error);

                console.warn(
                    `Failed to update Zuv Language Server to ${latestRelease.tag}: ${message}`
                );

                window.showWarningMessage(
                    `Could not update Zuv Language Server to ${latestRelease.tag}; using existing version.`
                );
            }
        }

        return serverPath;
    }

    const extensionVersion =
        getZuvVersion(context);

    const downloadUrls = latestRelease
        ? [latestRelease.url]
        : [
            `${GITHUB_LATEST_RELEASE_BASE}/${platform.asset}`,
            `${GITHUB_RELEASE_BASE}/v${extensionVersion}/${platform.asset}`
        ];

    await downloadAndInstall(
        downloadUrls,
        archivePath,
        binDirectory,
        serverPath,
        versionFile,
        latestRelease?.tag ?? null,
        latestRelease
            ? `Downloading Zuv Language Server ${latestRelease.tag}...`
            : 'Downloading Zuv Language Server...'
    );

    return serverPath;
}

export async function activate(
    context: ExtensionContext
): Promise<void> {
    try {
        /*
         * Find, update, or download the correct LSP.
         */
        const serverPath =
            await getLanguageServer(context);

        const serverOptions: Executable = {
            command: serverPath,

            options: {
                env: process.env
            }
        };

        const clientOptions: LanguageClientOptions = {
            documentSelector: [
                {
                    scheme: 'file',
                    language: 'zuv'
                }
            ],

            synchronize: {
                fileEvents:
                    workspace.createFileSystemWatcher(
                        '**/*.zv'
                    )
            }
        };

        client = new LanguageClient(
            'zuvLSP',
            'Zuv Language Server',
            serverOptions,
            clientOptions
        );

        client.start();
    } catch (error) {
        const message =
            error instanceof Error
                ? error.message
                : String(error);

        window.showErrorMessage(
            `Zuv Language Server failed to start: ${message}`
        );

        console.error(
            'Zuv Language Server error:',
            error
        );
    }
}

export function deactivate():
    Thenable<void> | undefined {

    if (!client) {
        return undefined;
    }

    return client.stop();
}
