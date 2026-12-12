# Texture system

The pinned Qt Base build has PNG disabled. The editor uses the existing vcpkg registry to pin libpng 1.6.55 under the libpng license. The editor reads trusted, project-relative paths after checking canonical paths stay under the project directory. The decoder reads PNG from memory independently of GPU allocation. Invalid or missing referenced files use a magenta placeholder. The T key refreshes decoded images and the GPU cache replaces resources by image identity.

The decoder accepts up to 64 MiB of compressed data and dimensions up to 4096 on each axis. Bytes are RGBA, top row first, with straight alpha. GPU texture RGB stores linear-premultiplied color encoded as sRGB and supports nearest and linear sampling. UV (0,0) is top left. ICC-managed workflows, streaming and mipmaps are future work.
