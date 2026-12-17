# Dockerfile for the AeroAsk C++ API (used by Render).
# Build stage: compile the tools, then build the search index from the sample data.
# Build and run stages use the SAME Debian release (trixie), so the compiled server always
# finds the system libraries it was built against (avoids "GLIBC_2.xx not found" crashes).
FROM debian:trixie AS build
RUN apt-get update && \
    apt-get install -y --no-install-recommends g++ curl ca-certificates 7zip && \
    rm -rf /var/lib/apt/lists/*
WORKDIR /app

COPY include ./include
COPY src ./src
COPY sample ./sample

# one-header HTTP library (same version as get_httplib.bat)
RUN mkdir -p third_party && \
    curl -fsSL -o third_party/httplib.h https://raw.githubusercontent.com/yhirose/cpp-httplib/v0.70.0/httplib.h

# libstdc++ is linked statically so the binaries run on the slim image below
ENV CXXFLAGS="-std=c++17 -O2 -pthread -static-libstdc++ -static-libgcc -Iinclude -Ithird_party"
RUN g++ $CXXFLAGS src/ForwardIndex.cpp -o forwardindex && \
    g++ $CXXFLAGS src/InvertedIndex.cpp -o invertedindex && \
    g++ $CXXFLAGS src/BarrelBuilder.cpp -o barrelbuilder && \
    g++ $CXXFLAGS src/AeroServer.cpp src/semantic_embedding.cpp -o aeroserver

# The FULL dataset: the official Aviation Stack Exchange dump of 2025-12-31 (77,883 posts).
# Posts.xml is 131 MB, too big for GitHub, so it is downloaded from archive.org while the image
# is built and checked against the published MD5. Set DATASET=sample to build from the small
# sample in the repo instead (quick test builds).
ARG DATASET=full
ARG DUMP_URL=https://archive.org/download/stackexchange_20251231/stackexchange_20251231/aviation.stackexchange.com.7z
ARG DUMP_MD5=4180e8a096741f9089bd2c4120ec33b9
RUN if [ "$DATASET" = "full" ]; then \
        curl -fL --retry 5 --retry-delay 10 -o /tmp/aviation.7z "$DUMP_URL" && \
        echo "$DUMP_MD5  /tmp/aviation.7z" | md5sum -c - && \
        SEVENZIP=$(command -v 7z || command -v 7zz) && \
        "$SEVENZIP" e /tmp/aviation.7z Posts.xml -odataset -y && \
        rm /tmp/aviation.7z; \
    else \
        mkdir -p dataset && cp sample/Posts_2000.xml dataset/Posts.xml; \
    fi

# Build the index (lexicon, forward index, inverted index, barrels), then drop the files
# the server never reads at run time (forward.bin, inverted.bin, termdir.bin) to keep the image small.
RUN ./forwardindex dataset/Posts.xml data/segment && \
    ./invertedindex data/segment && \
    ./barrelbuilder data/segment build balanced 64 && \
    rm -f data/segment/forward.bin data/segment/inverted.bin data/segment/termdir.bin

# Run stage: only the server and the index.
# Must stay on the same Debian release as the build stage above.
# Runs as user 1000 (required by Hugging Face Spaces); the data folder must be writable
# because the server saves added documents and feedback there.
FROM debian:trixie-slim
RUN useradd -m -u 1000 user
WORKDIR /app
COPY --from=build --chown=1000:1000 /app/aeroserver ./aeroserver
COPY --from=build --chown=1000:1000 /app/data ./data
USER user

# Hosts like Render set PORT; otherwise 8080 is used (Hugging Face reads app_port from README.md).
ENV PORT=8080
EXPOSE 8080
CMD ["sh", "-c", "exec ./aeroserver data/segment ${PORT:-8080}"]
