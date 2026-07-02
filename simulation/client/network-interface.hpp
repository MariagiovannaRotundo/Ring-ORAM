#include <iostream>
#include <cstring>
#include <unistd.h>
#include <arpa/inet.h>

#include "../server/RingORAMTree.hpp"

class Network_interface {

    private:

        RingORAMTree tree;

    public:

        //element_size is in bytes
        Network_interface(){}

        int close_connection(){
        
            tree.shutdown();
            std::cout << "closing the connection with the client" << std::endl;

            return 0;
        }



        int create_tree(uint64_t L, uint64_t B, uint64_t Z, uint64_t S, uint64_t log_n, uint64_t seed_bits, std::string & storage_filename, uint64_t num_buckets){

            tree.initialize_tree_instance(L, B, Z, S, log_n, seed_bits);
            tree.create_tree(storage_filename);

            return 0;

        }

        int fill_bucket(std::string & bucket_content, uint64_t bucket_index){

            tree.fill_bucket(bucket_index, bucket_content);

            return 0;
        }


        int load_tree(uint64_t L, uint64_t B, uint64_t Z, uint64_t S, uint64_t log_n, uint64_t seed_bits, std::string & filename_storage){
     
            tree.initialize_tree_instance(L, B, Z, S, log_n, seed_bits);
            tree.load_tree(filename_storage);

            return 0;
        }


        int get_path_metadata(size_t path_id, std::vector<std::string> & metadata, size_t metadata_size, size_t num_buckets){

            tree.get_path_metadata(path_id, metadata);

            return 0;
        }


        int get_path_blocks(size_t path_id, std::vector<size_t> & blocks_pos, std::vector<std::string> & blocks, bool xor_blocks, size_t B){

            tree.get_path_blocks(path_id, blocks_pos, blocks, xor_blocks);

            return 0;

        }


        int start_path_reshuffle(size_t path_id, std::vector<size_t> & blocks_pos, std::vector<std::string> & blocks, size_t B){

            tree.start_path_reshuffle(path_id, blocks_pos, blocks);

            return 0;

        }


        int end_path_reshuffle(size_t path_id, std::vector<std::string> & new_contents, size_t bucket_size){

            tree.end_path_reshuffle(path_id, new_contents);

            return 0;
                    
        }



        int start_bucket_early_reshuffle(size_t path_id, size_t bucket_level, std::vector<size_t> & blocks_pos, std::vector<std::string> & blocks, size_t B, size_t Z){
        
            tree.start_bucket_early_reshuffle(path_id, bucket_level, blocks_pos, blocks);

            return 0;
        }


        int end_bucket_early_reshuffle(size_t path_id, size_t bucket_level, std::string & new_content, size_t bucket_size){

            tree.end_bucket_early_reshuffle(path_id, bucket_level, new_content);

            return 0;

        }




};