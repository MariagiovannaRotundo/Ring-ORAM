# Ring-ORAM

Ring ORAM is a protocol for outsourcing encrypted data while hiding logical access patterns from the server. Data are stored on the server encrypted and structured as a perfect binary tree together with some encrypted dummy content. 
We provide a C++ client-server implementation that simplifies the development of algorithms and data structures relying on this protocol.

The library provides a high-level interface that manages Ring ORAM initialization, reads and updates, encryption, eviction, and reshuffling. Persistent client state enables sessions to resume without rebuilding the Ring ORAM instance, while optional XOR-based retrieval reduces the amount of data downloaded from the server during block retrieval.

## Dependencies

- CMake 3.10 or later
- A compiler supporting C++20
- [SDSL](https://github.com/simongog/sdsl-lite)
- [OpenSSL](https://www.openssl.org/)
- Boost 1.42 or later

Install the required libraries and their development headers before building the software. They must be available to the compiler and linker.


## Download and start the server (Ubuntu/Linux)

Clone the repository and enter its root directory:

```bash
git clone https://github.com/MariagiovannaRotundo/Ring-ORAM
cd Ring-ORAM
```

Build and start a server listening on port `5000`:

```bash
chmod +x start.sh
./start.sh 5000
```

This script builds the `server` executable and starts it on port `5000`. Replace `5000` with the desired listening port. Multiple server instances can run on different ports. Use separate files for independent ORAM instances. 

The client and server are separate processes and can run on different machines. 


## Configuration

Ring ORAM stores fixed-size data blocks. The following values are needed to configure a client:

| Parameter | C++ type | Description |
| --- | --- | --- |
| `N` | `size_t` | Number of logical data blocks to store. |
| `B` | `size_t` | Size of each data block, in bytes. |
| `Z` | `size_t` | Maximum number of real blocks in each tree node. This affects tree size and maintenance costs. |
| `seed_bits` | `size_t` | Length of the seed stored in the metadata, in bits. Use `128`; this is not an AES key-length selector. |
| `stash_capacity` | `size_t` | Maximum number of data blocks held in the client-side stash. |
| `IP` | `std::string` | Server IP address. |
| `PORT` | `int` | Server listening port. |

The implementation derives the eviction interval `A` and dummy-block parameter `S` from `Z`. They do not need to be supplied separately. Increasing `Z` changes the balance between storage requirements, maintenance frequency, and the work performed during maintenance. Its performance effects depend on the configuration and workload.

The stash capacity is not a limit on total client memory. The client also maintains the position map and cryptographic state, including initialization vectors (IVs) and authentication tags.


## Input data and persistent state

Ring ORAM instance initialization reads the data from a local text file containing one block per line. Prepare `N` blocks, each containing exactly `B` bytes of content. For example, a dataset with `N = 17` and `B = 7` contains 17 lines of seven-byte records. The record size is measured in bytes, not necessarily in characters.

The interface uses the following filenames, all represented as `std::string` values:

| Filename | Location | Purpose |
| --- | --- | --- |
| `blocks_file` | Client | Plaintext input data used to create and populate the tree. |
| `tree_file` | Server | Persistent Ring ORAM tree. |
| `position_map_file` | Client | Mapping from logical block identifiers to tree leaves. |
| `stash_file` | Client | Contents of the stash. |
| `query_count_file` | Client | Access counter used to schedule protocol maintenance. |
| `encryption_file` | Client | Cryptographic state required to resume access to the encrypted tree. |

Input data file is not changed from inizialization, and all other client-side files are overwritten when the client closes the connection with the server, storing the persistent state on the client. A session is restored by using the content of these files, thus different files must be usd for different Ring ORAM instances.



## Using the C++ high-level interface

The interface is defined in `client-server/client/client.hpp`. Adjust the include path to match your project layout. Your application must be compiled with C++20 support and linked against the required dependencies. The build configuration used by the included client example (in the following) provides a starting point for integrating the library into a custom application.

### Create a tree and read a block

The following example assumes that the server is listening on port `5000` and that `text_blocks.txt` contains 17 blocks of seven bytes each:

```cpp
#include <cstddef>
#include <string>
#include "client-server/client/client.hpp"

int main() {
    const size_t N = 17;
    const size_t B = 7;
    const size_t Z = 4;
    const size_t seed_bits = 128;
    const size_t stash_capacity = 5;

    std::string IP = "127.0.0.1";
    int PORT = 5000;
    const bool use_xor = true;

    std::string blocks_file = "text_blocks.txt";
    std::string tree_file = "example_tree.dat";
    std::string position_map_file = "example_position_map.dat";
    std::string stash_file = "example_stash.dat";
    std::string query_count_file = "example_query_count.dat";
    std::string encryption_file = "example_encryption.dat";

    Client client(B, N, Z, seed_bits);
    client.set_stash_capacity(stash_capacity);
    client.connect(PORT, IP);

    client.create(tree_file, blocks_file, position_map_file, stash_file);

    size_t block_id = 0;
    std::string block_content;
    client.read(block_id, block_content, use_xor);

    client.close(position_map_file, stash_file, query_count_file, encryption_file);

    return 0;
}
```

Block identifiers range from `0` to `N - 1`. The retrieved content is written to `block_content`.

Set `use_xor` to `true` to enable XOR-based retrieval where the server returns the XOR of the blocks, or `false` if the server must returns all the blocks and not their XOR. The library handles remapping, eviction, and reshuffling internally.


### Update a block

An update consists of two calls, made in this order while the connection is open:

```cpp
client.read_for_update(block_id, block_content, use_xor);

// Compute a replacement containing exactly B bytes.
std::string new_block_content = block_content;
new_block_content[0] = 'X';  // Example modification; B is positive.

client.write_updated(new_block_content);
```

Always complete a `read_for_update(...)` operation with `write_updated(...)` before starting another operation or closing the connection. The replacement must contain exactly `B` bytes. Passing the original, unchanged contents is also allowed.

Use this sequence in place of a read when an update is needed. It does not replace the final `close(...)` call.



### Resume an existing instance

In a later execution, use the same configuration and the saved filenames. After connecting, call `open(...)` instead of `create(...)`:

```cpp
Client client(B, N, Z, seed_bits);
client.set_stash_capacity(stash_capacity);
client.connect(PORT, IP);

client.open(tree_file, position_map_file, stash_file, query_count_file, encryption_file);

std::string block_content;
client.read(block_id, block_content, use_xor);

client.close(position_map_file, stash_file, query_count_file, encryption_file);
```

The variables in this snippet have the same meanings as in the creation example. `open(...)` restores the client state and selects the existing server-side tree. Reopening an instance does not require the original plaintext input file or rebuilding the tree.


## Build and run the included example

From the repository root, build the test executables:

```bash
chmod +x test.sh
./test.sh
```

The executables are located in `client-server/test`.

In one terminal, start the server:

```bash
cd client-server/test
./main_server 5000
```

If a server is already running on port `5000`, reuse that server rather than starting another on the same port.

In a second terminal, navigate to the repository's `client-server/test` directory and run:

```bash
./main_client 17 7 4 128 15 text_blocks.txt
```

The positional arguments are:

```text
./main_client N B Z seed_bits stash_capacity blocks_file
```

This example uses 17 blocks of seven bytes each, with at most four real blocks per bucket, a 128-bit metadata seed, and a stash capacity of 15 blocks. 

The command-line arguments shown above do not include the server address or port, but the command assumes that the example client is configured to connect to `127.0.0.1:5000`. 

## License

The software is distributed under the GNU General Public License v3.0.

