FROM node:22-bookworm-slim AS console
WORKDIR /web
COPY frontend/package*.json ./
RUN npm ci --no-audit --no-fund
COPY frontend/ .
ENV VITE_CACHEX_MODE=native
RUN npm run build

FROM debian:bookworm-slim AS build
RUN apt-get update && apt-get install -y --no-install-recommends cmake g++ make libboost-dev nlohmann-json3-dev && rm -rf /var/lib/apt/lists/*
WORKDIR /src
COPY CMakeLists.txt .
COPY include include
COPY src src
COPY tests tests
RUN cmake -S . -B /build -DCMAKE_BUILD_TYPE=Release && cmake --build /build --parallel 2 && ctest --test-dir /build --output-on-failure

FROM debian:bookworm-slim
RUN useradd --system --create-home cachex && mkdir /data && chown cachex /data
COPY --from=build /build/cachex-server /build/cachex-cli /usr/local/bin/
COPY --from=console /web/dist /web
ENV CACHEX_DATA=/data CACHEX_WEB=/web CACHEX_BIND=0.0.0.0
USER cachex
EXPOSE 6380
CMD ["cachex-server"]
