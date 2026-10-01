# Ring-ORAM

This repo provides two Ring ORAM implementations: one with real client-server communications (two processes that exchange information), and one that simulate Ring ORAM executing all its logic with the same process (no client-server communication).

## Dependencies

1. Cmake >= 3.10
2. Compiler supporting C++20
3. SDSL (https://github.com/simongog/sdsl-lite)
4. OpenSSL (https://www.openssl.org/)
5. Boost >= 1.42

## How to use the library



#### Client-server implementation

After the download of the code with ```git clone https://github.com/MariagiovannaRotundo/Ring-ORAM```, move in the cloned directory and create the executable for the server with ```cmake .``` and ```make```.

Start the server instance with ```./server PORT```, where *PORT* is the port the server will listening on to accept connections.


Then, create the main for the client with the below functions. The repo does not provide a main for the client (only an example!) that can be easily implemented by using the methods described below. Before to start the description of how to use this repo, we point out that the client needs the following information:

1. **N** (size_t): the number of real blocks that must be stored on the server 
2. **B** (size_t): the size of the blocks expressed in bytes
3. **Z** (size_t): the number of real blocks we want to store per each bucket/node of the Ring ORAM tree
4. **Seed's bits** (size_t): how many bits we want to use for the seeds in the metadata blocks
5. **Stash capacity** (size_t): the stash capacity expressed in number of blocks
6. **IP** (int): IP of the server
7. **PORT** (std::string): the port where the server is listening to accept connections (used in ```./server PORT```)

To create the Ring ORAM tree the code requires a file from which reading the real blocks. Then the state of each connection is stored on files when the connection is closed, so that a client can connect to the server and continue to perform queries by just starting a new connection. To do this the client needs the names of the following files (all std::string):

1. File containing the real blocks
2. Name of the file where the server stores the Ring ORAM tree
3. Name of the file where the client stores the content of the position map associated with the Ring ORAM tree
4. Name of the file where the client stores the content of the stash
5. Name of the file where the client stores the number of queries performed so far
6. Name of the file where the client stores the information needed for encrypt and decrypt the Ring ORAM blocks

Funtions:

1. Import the code in *client-server/client/client.hpp*
2. Create an instance of the object ```Client v_client(B, N, Z, seed's_bits);```
3. Set the capacity of the stash with ```v_client.set_stash_capacity(stash_capacity);```
4. Connect to the server with ```v_client.connect_to_server(PORT, IP);```
5. Create the Ring ORAM tree and store in it the real blocks with ```v_client.create_and_fill_tree(Ring_ORAM_tree_filename, real_block_filename, position_map_filename, stash_filename);```
6. Perform the read queries with ```v_client.query(block_id, string_where_store_the_block_content, true/false);```. Here set the flag to true is you want to use the XOR technique in the blocks retrieval from the server, false otherwise
7. Close the connection with the server with ```v_client.close_connection(position_map_filename, stash_filename, counting_queries_filename, encryption_filename);```


In case of reconnection to the server and loading of a Ring ORAM tree already created before the steps to follows are the same except for the number **5** that must be replaced as follow:

5. Load the tree and all the needed information with ```v_client.select_tree(Ring_ORAM_tree_filename, position_map_filename, stash_filename, counting_queries_filename, encryption_filename);```

To perform a write query, replace step 6 with the following two function calls, executed in this order. So, first we call:

6. ```v_client.start_query_with_update(block_id, string_where_store_the_block_content, true/false);``` where set the flag to true is you want to use the XOR technique in the blocks retrieval from the server, false otherwise

and then:

6. ```v_client.end_query_with_update(new_block_content);```

Note that when a query with writing is started using the first method of these last two, it must be concluded calling the second method. However, for second method can be called on any content of size B, included the one just retrieved.

#### Simulation implementation

Download of the code with ```git clone https://github.com/MariagiovannaRotundo/Ring-ORAM``` and write the main for the client using the same methods described above for the client-server implementation. 

Note that the only difference in the structure the code should have is that there is no server istance running. So, the point **4** in the list of functions above must be skipped.



Examples of main for the client instance are in the *test* directories.

## Run a test

Download of the code with ```git clone https://github.com/MariagiovannaRotundo/Ring-ORAM```.


Then, compile the code for the tests with

1. ```chmod +x test.sh```
2. ```./test.sh```

then, for the client-server implementation, launch as described below the exacutables in *client-server/test*

1. ```./main_server 5000```
2. ```./main_client 17 7 4 128 15 text_blocks.txt```

while for the simulation implementation, launch as described below the exacutables in *simulation/test*

- ```./main_client 17 7 4 128 15 text_blocks.txt```
