#include "../client/client.hpp"

int main(int argc, char* argv[]) {



    if(argc !=7){
        std::cout<<"main N B Z seed_bits stash_capacity blocks_file"<<std::endl;
        return 0;
    }



    size_t N = atoi(argv[1]);
    size_t B = atoi(argv[2]); //in bytes
    size_t Z = atoi(argv[3]);
    size_t seed_bits = atoi(argv[4]);
    size_t stash_capacity = atoi(argv[5]);

    std::string blocks_file(argv[6]);

    //INITIALIZATION PARAMETERS
    std::string ring_oram_filename = "text.txt"; //name of the file where the server will store the ring oram tree
    std::string position_map_file = "text_ps.txt"; //name of the file that will store the position map associated to the ring oram tree
    std::string stash_file = "text_stash.txt"; //name of the file that will contain the stash
    std::string counting_queries_files = "text_num_queries.txt"; //store the number of queries performed to keep track of when a path reshuffle must be performed
    std::string encryption_file = "text_crypto.txt"; //store the number of queries performed to keep track of when a path reshuffle must be performed


    std::string IP = "127.0.0.1";
    std::string block_content;


    //***************************** TEST 1 ************************/

    Client client_1(B, N, Z, seed_bits);
    client_1.set_stash_capacity(stash_capacity);
    client_1.get_client_state();

    client_1.connect_to_server(5000, IP); //after the connection a tree must be created, or loaded


    auto t0 = std::chrono::high_resolution_clock::now();
    client_1.create_and_fill_tree("text.txt", blocks_file, "text_ps.txt", "text_stash.txt");
    auto t1 = std::chrono::high_resolution_clock::now();
    auto ns = std::chrono::duration_cast<std::chrono::seconds>(t1 - t0).count();
    std::cout<<"time to create and fill the tree "<<ns<<" seconds"<<std::endl;

    client_1.close_connection(position_map_file, stash_file, counting_queries_files, encryption_file);


    client_1.connect_to_server(5000, IP); //after the connection a tree must be created, or loaded
    client_1.select_tree(ring_oram_filename, position_map_file, stash_file, counting_queries_files, encryption_file);

    //READ QUERIES
    t0 = std::chrono::high_resolution_clock::now();
    for(int j=0; j<5; j++){
        for(int i=0; i<N; i++){
            client_1.query(i, block_content, false);
        }
    }
    t1 = std::chrono::high_resolution_clock::now();
    ns = std::chrono::duration_cast<std::chrono::seconds>(t1 - t0).count();

    std::cout<<"time to perform "<<N*5<<"queries WITHOUT XOR TRICK "<<ns<<"seconds "<<std::endl;
    std::cout<<"amortized time per query "<<(float) ns/(N*5)<<" seconds"<<std::endl;


    //WRITE QUERIES
    t0 = std::chrono::high_resolution_clock::now();
    for(int i=0; i<N; i++){
        client_1.start_query_with_update(i, block_content, true);
        block_content[B-1] = 'z';
        client_1.end_query_with_update(block_content);
    }
    t1 = std::chrono::high_resolution_clock::now();
    ns = std::chrono::duration_cast<std::chrono::seconds>(t1 - t0).count();

    std::cout<<"time to perform "<<N<<"queries WITHOUT XOR TRICK "<<ns<<"seconds "<<std::endl;
    std::cout<<"amortized time per query "<<(float) ns/N<<" seconds"<<std::endl;


    //READ QUERIES
    t0 = std::chrono::high_resolution_clock::now();
    for(int j=0; j<5; j++){
        for(int i=0; i<N; i++){
            client_1.query(i, block_content, true);
        }
    }
    t1 = std::chrono::high_resolution_clock::now();
    ns = std::chrono::duration_cast<std::chrono::seconds>(t1 - t0).count();

    std::cout<<"time to perform "<<N*5<<"queries WITH XOR TRICK "<<ns<<"seconds "<<std::endl;
    std::cout<<"amortized time per query "<<(float) ns/(N*5)<<" seconds"<<std::endl;

    client_1.close_connection(position_map_file, stash_file, counting_queries_files, encryption_file);


    
    //***************************** TEST 2 ************************/

    Client client_2(B, N, Z, seed_bits);
    client_2.set_stash_capacity(stash_capacity);
    client_2.get_client_state();
    client_2.connect_to_server(5000, IP); 
    client_2.select_tree(ring_oram_filename, position_map_file, stash_file, counting_queries_files, encryption_file);
    
    for(int j=0; j<5; j++){
        for(int i=N-1; i>=0; i--){
            client_2.query(i, block_content, true);
        }
    }

    client_2.close_connection(position_map_file, stash_file, counting_queries_files, encryption_file);








    return 0;

}