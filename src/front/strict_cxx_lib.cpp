// MIT License, see LICENSE
// --strict on C++ input: what is known of the standard library, which the
// declarations in its headers do not say. The same facts Safe C++ loads from
// safecxx-std.apinotes and lists in SemaSafeCXX.cpp.

#include "front/strict_cxx_facts.h"

namespace Ftl {

// One class a line: name, kind (CxxLibClass), then its members by effect:
// r reads, k keeps elements, i invalidates, a allowed, b banned.
static constexpr StringView cxx_lib_table = R"(
function o b:target
move_only_function o
any o a:has_value,reset b:emplace
shared_ptr o r:operator*,operator->,operator[] i:operator=,reset a:get,use_count
weak_ptr o a:expired,lock,use_count
enable_shared_from_this o a:shared_from_this,weak_from_this
lock_guard v
unique_lock v a:owns_lock b:lock,unlock,try_lock,release,mutex
scoped_lock v
shared_lock v
vector o r:at,front,back,begin,end,rbegin,rend,cbegin,cend,data,operator[] i:insert,emplace,emplace_back,push_back,insert_range,append_range,erase,clear,reserve,resize,shrink_to_fit,assign,assign_range,operator=,pop_back,swap a:size,empty,capacity,crbegin,crend,max_size
basic_string o r:at,front,back,begin,end,rbegin,rend,crbegin,crend,cbegin,cend,data,operator[],find i:insert,push_back,append,replace,replace_with_range,insert_range,append_range,pop_back,erase,clear,reserve,resize,shrink_to_fit,swap,assign,assign_range,operator=,operator+= b:resize_and_overwrite a:size,length,empty,c_str,compare,find_first_of,rfind,substr,starts_with,ends_with,contains,find_last_of,find_first_not_of,find_last_not_of,max_size,capacity
deque o r:at,front,back,begin,end,rbegin,rend,crbegin,crend,cbegin,cend,data,operator[] k:push_back,push_front,emplace_back,emplace_front,append_range,prepend_range i:insert,emplace,insert_range,erase,clear,resize,shrink_to_fit,assign,assign_range,operator=,pop_front,pop_back,swap a:size,empty,max_size
list o r:front,back,begin,end,rbegin,rend,crbegin,crend,cbegin,cend k:push_back,push_front,emplace_back,emplace_front,insert,emplace,insert_range,append_range,prepend_range,splice,reverse,sort,merge a:size,empty,pop_front,pop_back,swap,max_size i:clear,erase,resize
set o r:begin,end,rbegin,rend,crbegin,crend,cbegin,cend,find,lower_bound,upper_bound,equal_range k:insert,emplace,emplace_hint,try_emplace,insert_range,merge i:clear,operator=,erase,extract a:size,empty,count,contains,max_size,key_comp,value_comp
multiset o r:begin,end,rbegin,rend,crbegin,crend,cbegin,cend,find,lower_bound,upper_bound,equal_range k:insert,emplace,emplace_hint,try_emplace,insert_range,merge i:clear,operator= a:count,contains,max_size,key_comp,value_comp,size,empty
map o r:at,begin,end,rbegin,rend,crbegin,crend,cbegin,cend,find,lower_bound,upper_bound,equal_range k:insert,emplace,emplace_hint,try_emplace,insert_range,merge i:clear,operator=,operator[],extract,erase,insert_or_assign a:size,empty,contains,count,max_size,key_comp,value_comp
multimap o r:begin,end,rbegin,rend,crbegin,crend,cbegin,cend,find,lower_bound,upper_bound,equal_range k:insert,emplace,emplace_hint,try_emplace,insert_range,merge i:clear,operator= a:count,contains,max_size,key_comp,value_comp,size,empty
unordered_set o r:begin,end,cbegin,cend,find,equal_range k:insert,emplace,emplace_hint,try_emplace,insert_range,merge,rehash,reserve,max_load_factor i:clear,operator= a:count,contains,max_size,size,empty,bucket_count,max_bucket_count,bucket_size,bucket,load_factor
unordered_multiset o r:begin,end,cbegin,cend,find,equal_range k:insert,emplace,emplace_hint,try_emplace,insert_range,merge,rehash,reserve,max_load_factor i:clear,operator= a:count,contains,max_size
unordered_map o r:at,begin,end,cbegin,cend,find,equal_range k:insert,emplace,emplace_hint,try_emplace,insert_range,merge,rehash,reserve,max_load_factor i:clear,operator=,operator[] a:size,empty,count,contains,max_size,bucket_count,max_bucket_count,bucket_size,bucket,load_factor
unordered_multimap o r:begin,end,cbegin,cend,find,equal_range k:insert,emplace,emplace_hint,try_emplace,insert_range,merge,rehash,reserve,max_load_factor i:clear,operator= a:count,contains,max_size
flat_set o r:begin,end,rbegin,rend,crbegin,crend,cbegin,cend,find,lower_bound,upper_bound,equal_range i:insert,emplace,emplace_hint,try_emplace,insert_or_assign,insert_range,merge,extract,erase,clear,replace,operator= a:count,contains,max_size,key_comp,value_comp
flat_multiset o r:begin,end,rbegin,rend,crbegin,crend,cbegin,cend,find,lower_bound,upper_bound,equal_range i:insert,emplace,emplace_hint,try_emplace,insert_or_assign,insert_range,merge,extract,erase,clear,replace,operator= a:count,contains,max_size,key_comp,value_comp
flat_map o r:at,begin,end,rbegin,rend,crbegin,crend,cbegin,cend,find,lower_bound,upper_bound,equal_range i:insert,emplace,emplace_hint,try_emplace,insert_or_assign,insert_range,merge,extract,erase,clear,replace,operator=,operator[] a:count,contains,max_size,key_comp,value_comp
flat_multimap o r:begin,end,rbegin,rend,crbegin,crend,cbegin,cend,find,lower_bound,upper_bound,equal_range i:insert,emplace,emplace_hint,try_emplace,insert_or_assign,insert_range,merge,extract,erase,clear,replace,operator= a:count,contains,max_size,key_comp,value_comp
priority_queue o i:push,emplace,push_range,pop,operator= a:size,empty,top
unique_ptr o r:operator*,operator->,operator[] i:reset,operator=,swap,release a:get
array o r:at,front,back,begin,end,rbegin,rend,crbegin,crend,cbegin,cend,data,operator[] i:fill a:size,empty,max_size
optional o r:value,operator*,operator-> i:emplace,operator=,swap,value_or a:has_value,reset
expected o r:value,operator*,operator-> i:error,value_or,operator= a:has_value
span ? r:front,back,begin,end,rbegin,rend,data,operator[] i:operator= a:size,empty,first,last,subspan,size_bytes
basic_string_view ? r:at,front,back,begin,end,rbegin,rend,crbegin,crend,cbegin,cend,data,operator[],find a:size,empty,substr,remove_prefix,compare,remove_suffix,length,max_size,starts_with,ends_with,contains,rfind,find_first_of,find_last_of,find_first_not_of,find_last_not_of
queue o r:front,back i:emplace,pop,push a:size,empty
valarray o r:operator[]
bitset o r:operator[] i:set a:size,count,any,all,none,test,to_string,to_ulong,to_ullong
__bounded_iter ? r:operator*,operator-> i:operator++,operator--,operator+=,operator=
__static_bounded_iter ? r:operator*,operator-> i:operator++
__wrap_iter ? r:operator*,operator->
__map_iterator ? r:operator*,operator-> i:operator++
__map_const_iterator ? r:operator*,operator-> i:operator++
__tree_iterator ? r:operator*,operator->
__tree_const_iterator ? r:operator*,operator-> i:operator--
__deque_iterator ? r:operator*,operator-> i:operator++
reverse_iterator ? r:operator*,operator->
initializer_list ? r:begin,end a:size
__set_node_handle_specifics ? r:value
__basic_node_handle o a:empty
__map_node_handle_specifics ? a:mapped
stack o a:size,empty,top,pop,emplace i:push
variant o a:emplace,index,valueless_by_exception
__optional_destruct_base o a:reset
__optional_storage_base o a:has_value
__bind o
exception o a:what
logic_error o a:what
runtime_error o a:what
error_category o a:message
error_code w a:message,value
error_condition w a:message,value
system_error w
mutex o b:lock,unlock,try_lock,native_handle
shared_mutex o
condition_variable o a:notify_one,notify_all,wait,wait_for,wait_until
condition_variable_any o a:notify_one,notify_all,wait,wait_for,wait_until
thread o a:joinable b:join,detach
jthread o a:join,joinable,get_id,hardware_concurrency,swap b:detach,native_handle
__thread_id o
stop_token o a:stop_requested,stop_possible
future o
__atomic_base o a:load,is_lock_free,store,fetch_add,fetch_sub,exchange
complex o a:real,imag
slice o
slice_array n
mask_array n
indirect_array n
locale o a:classic,name b:global
ctype n a:toupper,tolower,is
numpunct o
ios_base o b:register_callback,iword,pword,sync_with_stdio a:flags,precision,setf,width
failure w
basic_ios o b:rdbuf,tie,set_rdbuf,init,move,swap a:eof,fail,good,bad,fill,imbue,clear,rdstate,flags,precision,setf,unsetf,width
basic_istream o b:swap a:read,get,peek
basic_ostream o b:swap a:write,flush,put
basic_streambuf n
basic_filebuf o
basic_ifstream o a:is_open,close,rdbuf
basic_ofstream o a:is_open,close
basic_fstream o a:is_open,close
basic_stringstream o a:str,view
basic_istringstream o a:str
basic_ostringstream o a:str
__iom_t5 o
__iom_t6 o
basic_format_string n
char_traits o a:eof,length,to_char_type,to_int_type,eq,lt,eq_int_type,not_eof
numeric_limits ? a:min,max,lowest,epsilon,infinity,quiet_NaN,signaling_NaN,denorm_min,round_error
reference_wrapper ? a:get
source_location o a:current,file_name,function_name,line,column
__impl o
coroutine_handle n a:address,from_address b:destroy,resume,from_promise
suspend_always ? a:await_ready,await_suspend,await_resume
suspend_never ? a:await_ready,await_suspend,await_resume
__insert_return_type o
__bind_back_t o
mersenne_twister_engine o a:min,max
linear_congruential_engine o
subtract_with_carry_engine o
discard_block_engine o
shuffle_order_engine o
independent_bits_engine o
random_device o a:min,max,entropy
uniform_int_distribution o a:a,b,min,max
uniform_real_distribution o a:a,b,min,max
normal_distribution o a:mean,stddev,min,max
bernoulli_distribution o
basic_regex o
match_results n
sub_match n
basic_iostream o b:swap
default_sentinel_t o
unreachable_sentinel_t o
path o r:begin,end i:operator=,operator/=,assign a:empty,extension,filename,native,parent_path,string,stem,has_root_name,has_root_directory,has_root_path,has_relative_path,has_parent_path,has_filename,has_stem,has_extension,is_absolute,is_relative,root_name,root_directory,root_path,relative_path,lexically_normal,lexically_relative,lexically_proximate,generic_string,wstring,u8string,u16string,u32string,generic_wstring,generic_u8string,generic_u16string,generic_u32string
iterator ? r:operator*,operator-> i:operator++
directory_iterator o r:operator*,operator-> i:operator++
recursive_directory_iterator o r:operator*,operator-> i:operator++
directory_entry o a:path,is_regular_file,is_directory,is_symlink,exists,file_size,status,symlink_status,is_block_file,is_character_file,is_fifo,is_socket,is_other,hard_link_count,last_write_time
file_status o a:type,permissions
filesystem_error w
transform_view ? r:begin,end
__iterator ? r:operator* i:operator++
take_view ? r:begin,end
in_fun_result o
in_in_result o
in_out_result o
__pipeable o
polymorphic_allocator v
monotonic_buffer_resource v i:release
unsynchronized_pool_resource v i:release
synchronized_pool_resource v i:release
duration o a:count,zero,min,max
time_point o a:time_since_epoch,min,max
steady_clock ? a:now
system_clock ? a:now,to_time_t
year o a:is_leap,ok,min,max
month o a:ok
day o a:ok
year_month o a:year,month,ok
year_month_day o a:ok,year,month,day
month_day o a:month,day,ok
__value_func o
safe ?
guarded ?
task ?
)";

// The classes a program may use. One with no line above owns what it holds, and with '?' after it nothing is known of that.
static constexpr StringView cxx_lib_types = R"(
function enable_shared_from_this bad_function_call any bad_any_cast jthread stop_token mutex scoped_lock 
lock_guard unique_lock atomic condition_variable condition_variable_any basic_string basic_string_view 
basic_format_string char_traits allocator polymorphic_allocator memory_resource monotonic_buffer_resource 
unsynchronized_pool_resource synchronized_pool_resource vector array span unique_ptr default_delete 
shared_ptr weak_ptr optional nullopt_t expected unexpected unexpect_t bad_expected_access source_location 
variant monostate pair tuple map set multimap multiset unordered_map unordered_set deque list queue stack 
priority_queue less greater less_equal greater_equal equal_to not_equal_to hash plus minus multiplies 
identity exception runtime_error logic_error invalid_argument out_of_range length_error domain_error 
range_error overflow_error underflow_error bad_alloc bad_weak_ptr bad_variant_access bad_optional_access 
bad_cast failure exception_ptr basic_ostream basic_istream basic_iostream basic_ostringstream 
basic_istringstream basic_stringstream basic_ifstream basic_ofstream basic_fstream path directory_entry 
file_status space_info filesystem_error error_code error_condition error_category system_error basic_ios 
ios_base locale duration time_point year month day year_month month_day year_month_day steady_clock 
system_clock high_resolution_clock? ratio numeric_limits initializer_list bitset complex 
mersenne_twister_engine uniform_int_distribution uniform_real_distribution normal_distribution random_device 
in_place_t in_place_index_t id? file_clock? integral_constant reverse_iterator move_iterator? 
back_insert_iterator? ostream_iterator? directory_iterator recursive_directory_iterator insert_return_type? 
strong_ordering weak_ordering partial_ordering
)";

static constexpr StringView cxx_lib_functions = R"(
move forward swap exchange as_const min max minmax clamp make_pair make_tuple make_optional make_unique 
make_shared any_cast get get_if holds_alternative visit to_string stoi stol stoll stoul stoull stof stod 
stold getline size ssize empty begin end cbegin cend rbegin rend hash gcd lcm midpoint cmp_less cmp_equal 
cmp_not_equal cmp_greater cmp_less_equal cmp_greater_equal in_range to_integer get_default_resource 
new_delete_resource dynamic_pointer_cast sleep_for sleep_until yield get_id format print println sort 
stable_sort partial_sort nth_element find find_if find_if_not count count_if any_of all_of none_of for_each 
transform copy copy_if fill generate reverse iter_swap rotate unique remove remove_if replace replace_if 
accumulate reduce iota min_element max_element minmax_element lower_bound upper_bound equal_range 
binary_search is_sorted erase erase_if equal mismatch contains fold_left adjacent_find is_sorted_until 
is_partitioned partition_point partition stable_partition find_end find_first_of is_permutation make_heap 
is_heap rotate_copy reverse_copy remove_copy remove_copy_if replace_copy replace_copy_if unique_copy merge 
set_union set_intersection set_difference set_symmetric_difference lexicographical_compare includes shuffle 
abs labs llabs fabs sqrt cbrt pow exp exp2 log log2 log10 sin cos tan asin acos atan atan2 sinh cosh tanh 
hypot floor ceil round lround llround trunc fmod remainder fmin fmax copysign nextafter nexttoward fma ldexp 
isnan isinf isfinite signbit isnormal fpclassify isgreater isgreaterequal isless islessequal islessgreater 
isunordered nearbyint rint scalbn scalbln lerp isalpha isdigit isalnum isspace isupper islower isxdigit 
ispunct isprint iscntrl toupper tolower conj arg norm proj has_single_bit popcount countl_zero countr_zero 
countl_one countr_one bit_width bit_floor rotl rotr bit_cast as_bytes printf fprintf puts putchar fputs 
equivalent strlen strcmp strtol strtoll strtoul strtoull strtod strtof atoi atol atoll atof abort time clock exists 
is_directory is_regular_file file_size create_directory create_directories remove_all rename 
temp_directory_path copy_file is_empty is_fifo is_socket is_block_file is_character_file is_other status_known hard_link_count space current_path absolute status symlink_status is_symlink last_write_time read_symlink 
canonical weakly_canonical relative proximate getenv socket setsockopt bind connect listen accept close 
shutdown htons htonl ntohs ntohl inet_pton send recv read write getsockopt getpeername getsockname inet_ntop 
poll fcntl signal fflush __error __errno_location generic_category system_category make_error_code 
make_error_condition __builtin_constant_p _OSSwapInt16 _OSSwapInt32 __bswap_16 __bswap_32 __builtin_bswap16 
__builtin_bswap32 __uint16_identity __uint32_identity _Exit current_exception rethrow_exception 
uncaught_exceptions make_exception_ptr throw_with_nested rethrow_if_nested __builtin_expect __assert_rtn 
__assert_fail __assert is_constant_evaluated __builtin_is_constant_evaluated back_inserter front_inserter 
endl flush setprecision setw setfill boolalpha fixed hex dec
)";

// Methods of a container that a const one has in a second form, for reading.
static constexpr StringView cxx_lib_writable_forms = "at front back begin end rbegin rend data operator[]";

static StringView cxx_word(StringView& s, StringView ends) {
    usize b = 0;
    while (b < s.size() && ends.find(s[b]) != StringView::npos) ++b;
    usize e = b;
    while (e < s.size() && ends.find(s[e]) == StringView::npos) ++e;
    StringView w = s.substr(b, e - b);
    s.remove_prefix(e);
    return w;
}

static StringMap<CxxLibClass> cxx_read_classes() {
    StringMap<CxxLibClass> out;
    for (StringView rest = cxx_lib_table; !rest.empty();) {
        StringView line = cxx_word(rest, "\n"), name = cxx_word(line, " "), kind = cxx_word(line, " ");
        if (name.empty() || kind.empty()) continue;
        CxxLibClass& c = out[String(name)];
        c.kind = kind[0];
        for (StringView g = cxx_word(line, " "); !g.empty(); g = cxx_word(line, " ")) {
            CxxEffect e = g[0] == 'r' ? CxxEffect::Reads : g[0] == 'k' ? CxxEffect::Keeps : g[0] == 'i' ? CxxEffect::Invalidates
                : g[0] == 'b' ? CxxEffect::Banned : CxxEffect::Allowed;
            g.remove_prefix(2);
            for (StringView m = cxx_word(g, ","); !m.empty(); m = cxx_word(g, ",")) c.members[interner().intern(m)] = e;
        }
    }
    StringView listed = cxx_lib_types;
    for (StringView n = cxx_word(listed, " \n"); !n.empty(); n = cxx_word(listed, " \n"))
        if (!n.ends_with('?')) out.try_emplace(String(n), CxxLibClass{'o', {}});
    return out;
}

// Whether a list of this file, or of the refused words, has the name.
static bool cxx_in_list(StringView list, StringView name) {
    static thread_local UnorderedMap<const char*, UnorderedSet<u32>> read;
    auto [it, first] = read.try_emplace(list.data());
    for (StringView n = first ? cxx_word(list, " \n?") : StringView(); !n.empty(); n = cxx_word(list, " \n?")) it->second.insert(interner().intern(n));
    return it->second.contains(interner().intern(name));
}

const CxxLibClass* cxx_lib_class(StringView name) {
    static thread_local const StringMap<CxxLibClass> table = cxx_read_classes();
    auto it = table.find(String(name));
    return it == table.end() ? nullptr : &it->second;
}

bool cxx_lib_writable_form(StringView member) { return cxx_in_list(cxx_lib_writable_forms, member); }
bool cxx_lib_type_listed(StringView name) { return cxx_reserved(name) || cxx_in_list(cxx_lib_types, name); }
bool cxx_lib_function_listed(StringView name) { return cxx_in_list(cxx_lib_functions, name); }

// ---- What calls do and classes are
//
// The names from here on are compared, not asked for: without the mark, each would add its declaration to the library image that every build carries.
//@names-reported (compared)

// 'name' is a function, '.name' a member of any class, 'class.name' a member of that one. '__ftl_...' is what the front
// end makes of an operation on its own string or vector: this is the one place that says what those do.
static constexpr struct { CxxAct act; StringView of; } cxx_acts[] = {
    {CxxAct::First, ".begin .cbegin .rbegin .crbegin begin cbegin rbegin crbegin"},
    {CxxAct::Last, ".end .cend .rend .crend end cend rend crend"},
    {CxxAct::Walks, "next prev advance distance"},
    {CxxAct::Wraps, "make_move_iterator"},
    {CxxAct::AppendsTo, "back_inserter front_inserter"},
    {CxxAct::Finds, "find find_if lower_bound upper_bound max_element min_element search adjacent_find copy copy_n transform"},
    {CxxAct::TakesRange, ".assign .append"},
    {CxxAct::Inserts, ".insert .insert_range .insert_or_assign .emplace .emplace_hint"},
    {CxxAct::Cuts, ".erase .replace"},
    {CxxAct::Middle, "rotate rotate_copy nth_element partial_sort inplace_merge"},
    {CxxAct::SwapsAt, "iter_swap iter_move"},
    {CxxAct::At, ".at"},
    {CxxAct::Ends, ".front .back stack.top priority_queue.top"},
    {CxxAct::Data, ".data"},
    {CxxAct::Size, ".size .length size ssize"},
    {CxxAct::Empty, ".empty"},
    {CxxAct::Adds, ".push .push_back .push_front .emplace_back .emplace_front __ftl_vec_push_slot __ftl_str_push"},
    {CxxAct::AddsCount, "__ftl_vec_resize __ftl_str_set"},
    {CxxAct::TakesOne, ".pop_front .pop_back queue.pop stack.pop priority_queue.pop"},
    {CxxAct::ShrinksTo, "__ftl_str_resize_zeroed"},
    {CxxAct::Resizes, ".resize .assign"},
    {CxxAct::Fills, ".fill"},
    {CxxAct::Removes, ".erase .extract .splice erase erase_if"},
    {CxxAct::Splices, ".merge .splice"},
    {CxxAct::Builds, ".emplace .emplace_back .emplace_front .emplace_hint .try_emplace .insert_or_assign"},
    {CxxAct::Checks, "__ftl_hard_index"},
    {CxxAct::AssignsRange, "__ftl_range_assign"},
    {CxxAct::Part, ".first .last .subspan"},
    {CxxAct::Shortens, ".remove_prefix .remove_suffix"},
    {CxxAct::Compacts, "remove_if remove unique"},
    {CxxAct::Moves, "move forward"},
    {CxxAct::Same, "move forward as_const"},
    {CxxAct::Swaps, ".swap swap"},
    {CxxAct::Exchanges, "exchange"},
    {CxxAct::Empties, ".clear"},
    {CxxAct::Resets, ".reset"},
    {CxxAct::Releases, ".release"},
    {CxxAct::Reaches, ".get"},
    {CxxAct::PointsAt, ".get .release .c_str .what .address"},
    {CxxAct::HasValue, ".has_value"},
    {CxxAct::OfSome, "max min minmax"},
    {CxxAct::Classifies, "isalnum isalpha isblank iscntrl isdigit isgraph islower isprint ispunct isspace isupper isxdigit tolower toupper"},
    {CxxAct::Starts, "safe.join"},
    {CxxAct::Fails, "expected.error"},
    {CxxAct::MayBeEmpty, ".lock dynamic_pointer_cast"},
    {CxxAct::Terminated, ".c_str __ftl_str_cstr .what .file_name .function_name getenv"},
    {CxxAct::Lasting, ".file_name .function_name getenv"},
    {CxxAct::Address, "to_address addressof"},
    {CxxAct::Makes, "make_unique make_shared allocate_shared make_optional make_pair make_tuple"},
    {CxxAct::Selects, "get get_if __ftl_bad_variant"},
    {CxxAct::UsesOnce, R"(sort stable_sort partial_sort nth_element for_each for_each_n find_if find_if_not count_if any_of all_of none_of
        transform accumulate reduce remove_if replace_if copy_if partition stable_partition generate generate_n min_element
        max_element minmax_element lower_bound upper_bound equal_range binary_search adjacent_find unique is_sorted mismatch
        equal inner_product transform_reduce erase_if is_partitioned partition_point find_end find_first_of is_permutation
        make_heap is_heap is_sorted_until remove_copy_if replace_copy_if unique_copy merge set_union set_intersection
        set_difference set_symmetric_difference lexicographical_compare includes fold_left min max minmax clamp visit
        .wait .wait_for .wait_until)"},
    {CxxAct::Writes, R"(move move_backward uninitialized_move uninitialized_move_n shift_left shift_right swap swap_ranges iter_swap sort stable_sort
        partial_sort partial_sort_copy nth_element remove remove_if remove_copy remove_copy_if unique unique_copy reverse reverse_copy rotate
        rotate_copy partition partition_copy partition_point stable_partition shuffle fill fill_n generate generate_n iota replace replace_if
        replace_copy replace_copy_if inplace_merge exchange erase erase_if next_permutation prev_permutation getline)"},
    {CxxAct::Calm, R"(move forward as_const make_unique make_shared make_optional make_pair make_tuple tie swap exchange to_string get get_if
        holds_alternative static_pointer_cast dynamic_pointer_cast getline abs sqrt isnan stoi ssize size print println format)"},
    {CxxAct::Folds, "accumulate reduce fold_left inner_product transform_reduce"},
    {CxxAct::ThroughPointer, "__ftl_fnptr_call"},
    {CxxAct::StoresValue, "fill fill_n replace replace_if"},
    {CxxAct::StoresResult, "generate generate_n transform"},
    {CxxAct::Each, "for_each for_each_n"},
    {CxxAct::Picks, "max min clamp .value_or"},
    {CxxAct::Binds, "bind bind_front bind_back"},
    {CxxAct::Throws, "make_exception_ptr throw_with_nested"},
    {CxxAct::Truncates, "duration_cast"},
    {CxxAct::BitCast, "bit_cast"},
    {CxxAct::AsBytes, "as_bytes"},
    {CxxAct::SetsLoad, ".max_load_factor"},
    {CxxAct::Waits, ".wait .wait_for .wait_until"},
    {CxxAct::LooksFrom, ".find .rfind .find_first_of .find_last_of .find_first_not_of .find_last_not_of"},
    {CxxAct::DefaultResource, "get_default_resource new_delete_resource"},
    {CxxAct::Raw, R"(send sendto sendmsg recv recvfrom recvmsg read write pread pwrite readv writev poll ppoll select setsockopt getsockopt
        bind connect accept accept4 getsockname getpeername inet_pton inet_ntop getaddrinfo ioctl fcntl epoll_wait epoll_ctl)"},
    {CxxAct::Closes, "close"},
    {CxxAct::Leaves, "__ftl_throw_point"},
    {CxxAct::Coroutine, R"(return_value return_void await_transform yield_value unhandled_exception initial_suspend final_suspend get_return_object
        await_ready await_suspend await_resume)"},
};

// Classes by name without 'std::', or with '::' first for one that is not the library's. '*' stands for any text, and
// '-' takes away what a name before it gave.
static constexpr struct { CxxIs is; StringView of; } cxx_traits[] = {
    {CxxIs::View, "*span *string_view *iterator *_iter *_view *reference_wrapper *initializer_list -filesystem::*iterator"},
    {CxxIs::Iterator, "*iter*"},
    {CxxIs::Unchecked, "*iter* -*contig_iter* -*bounded_iter* -*wrap_iter* -*reverse_iterator* -*move_iterator* -*insert_iterator* -*stream* -*directory*"},
    {CxxIs::Listing, "filesystem::*iter*"},
    {CxxIs::Inserter, "*insert_iterator*"},
    {CxxIs::StreamIterator, "*stream*iterator"},
    {CxxIs::InitList, "initializer_list"},
    {CxxIs::Holder, R"(vector array deque list map set multimap multiset unordered_map unordered_set unordered_multimap unordered_multiset optional
        expected variant pair tuple unique_ptr shared_ptr weak_ptr stack queue priority_queue any)"},
    {CxxIs::Counted, "vector basic_string span basic_string_view"},
    {CxxIs::Array, "array"},
    {CxxIs::Span, "span"},
    {CxxIs::Text, "basic_string"},
    {CxxIs::TextView, "*string_view"},
    {CxxIs::Map, "*map"},
    {CxxIs::PointerMade, R"(vector deque list set multiset map multimap unordered_set unordered_multiset unordered_map unordered_multimap flat_set
        flat_multiset flat_map flat_multimap array optional span bitset basic_ios filesystem::path filesystem::directory_entry)"},
    {CxxIs::Smart, "unique_ptr shared_ptr"},
    {CxxIs::Shared, "shared_ptr"},
    {CxxIs::Weak, "weak_ptr enable_shared_from_this"},
    {CxxIs::Fallible, "optional expected ::safe::result"},
    {CxxIs::Pair, "pair"},
    {CxxIs::Tuple, "tuple"},
    {CxxIs::Inline, "array pair tuple optional"},
    {CxxIs::Single, "optional unique_ptr shared_ptr function"},
    {CxxIs::Choice, "variant"},
    {CxxIs::Function, "function"},
    {CxxIs::Movable, "::safe::task"},
    {CxxIs::TakesTurns, "::safe::guarded ::safe::synchronized"},
    {CxxIs::SharesReads, "::safe::synchronized"},
    {CxxIs::Guard, "::safe::guard ::safe::read_guard ::safe::write_guard"},
    {CxxIs::OneThread, "function move_only_function any exception_ptr"},
    {CxxIs::BuildsPart, "tuple variant expected unexpected any pair optional"},
    {CxxIs::Repointed, "pair tuple reference_wrapper variant"},
    {CxxIs::Followed, "pair expected optional unexpected vector array deque"},
    {CxxIs::NoViews, "function hash less greater equal_to initializer_list"},
    {CxxIs::Refused, "*reference_wrapper"},
    {CxxIs::Unset, "chrono::duration chrono::time_point chrono::year chrono::month chrono::day chrono::year_month_day chrono::year_month chrono::month_day"},
    {CxxIs::Storage, "variant function expected optional array"},
    {CxxIs::OpenFields, R"(filesystem::path filesystem::space_info basic_stringstream pair tuple array complex exception_ptr variant function expected optional atomic basic_istream basic_ostream
        basic_iostream basic_ios ios_base __ftl_co_* *_result *div_t)"},
    {CxxIs::Tag, "in_place_t in_place_index_t unexpect_t allocator_arg_t piecewise_construct_t"},
    {CxxIs::NullValue, "nullopt_t unexpected"},
    {CxxIs::Lock, "unique_lock lock_guard scoped_lock shared_lock"},
    {CxxIs::HandedOn, "unique_lock"},
    {CxxIs::Mutex, "mutex"},
    {CxxIs::Condition, "condition_variable*"},
    {CxxIs::Thread, "thread jthread"},
    {CxxIs::Atomic, "atomic atomic_flag"},
    {CxxIs::Stream, "*stream"},
    {CxxIs::Erased, "any"},
    {CxxIs::Traits, "char_traits allocator"},
    {CxxIs::Allocator, "*polymorphic_allocator"},
    {CxxIs::Resource, "*_resource"},
    {CxxIs::Arena, "pmr::*_resource ::pmr::*_resource -*pmr::memory_resource"},
    {CxxIs::CoroutineHandle, "*coroutine_handle"},
    {CxxIs::Task, "::*task"},
    {CxxIs::Fixed, "source_location"},
    {CxxIs::MakesAll, "pair tuple array"},
    {CxxIs::MakesFirst, "variant expected"},
};

CxxActs cxx_lib_acts(StringView cls, StringView name) {
    static thread_local const StringMap<CxxActs> table = [] {
        StringMap<CxxActs> out;
        for (auto [act, rest] : cxx_acts)
            for (StringView n = cxx_word(rest, " \n"); !n.empty(); n = cxx_word(rest, " \n")) out[String(n)].add(act);
        return out;
    }();
    CxxActs r;
    for (const String& key : {cls.empty() ? String(name) : "." + String(name), String(cls) + "." + String(name)})
        if (auto it = table.find(key); it != table.end()) r.bits |= it->second.bits;
    return r;
}

static bool cxx_matches(StringView s, StringView with) {
    const usize star = with.find('*');
    if (star == StringView::npos) return s == with;
    if (!s.starts_with(with.substr(0, star))) return false;
    for (usize i = star; i <= s.size(); ++i)
        if (cxx_matches(s.substr(i), with.substr(star + 1))) return true;
    return false;
}

CxxTraits cxx_lib_traits(StringView full) {
    static thread_local StringMap<CxxTraits> known;
    auto [it, first] = known.try_emplace(String(full));
    if (!first) return it->second;
    const String name = full.starts_with("std::") ? String(full.substr(5)) : "::" + String(full);
    for (auto [is, rest] : cxx_traits)
        for (StringView n = cxx_word(rest, " \n"); !n.empty(); n = cxx_word(rest, " \n")) {
            const bool takes = n[0] == '-';
            // A pattern of the library's says nothing of a class of the program.
            if (n.substr(takes).starts_with("::") != name.starts_with("::") || !cxx_matches(name, n.substr(takes))) continue;
            if (takes) it->second.bits &= ~CxxTraits::bit(is);
            else it->second.add(is);
        }
    return it->second;
}

CxxOp cxx_operator(StringView m) {
    if (!m.starts_with("operator") || (m.size() > 8 && (std::isalnum(u8(m[8])) || m[8] == '_'))) return CxxOp::None;
    static constexpr struct { StringView text; CxxOp op; } table[] = {
        {"=", CxxOp::Assign}, {"[]", CxxOp::Index}, {"*", CxxOp::Star}, {"->", CxxOp::Arrow}, {"()", CxxOp::Call}, {"==", CxxOp::Equal}, {"!=", CxxOp::Unequal},
        {"<", CxxOp::Order}, {">", CxxOp::Order}, {"<=", CxxOp::Order}, {">=", CxxOp::Order}, {"<=>", CxxOp::Order},
        {"++", CxxOp::Step}, {"--", CxxOp::Step}, {"+=", CxxOp::Step}, {"-=", CxxOp::Step}, {">>", CxxOp::In}, {" bool", CxxOp::Bool}, {"+", CxxOp::Plus}};
    for (auto& [text, op] : table)
        if (m.substr(8) == text) return op;
    return CxxOp::Other;
}

// ---- The built-in library's own names

static StringView cxx_pair(InitList<Pair<StringView, StringView>> table, StringView n) {
    for (auto& [from, to] : table)
        if (n == from) return to;
    return {};
}

StringView cxx_public_class(StringView n) {
    return cxx_pair({{"string_view", "basic_string_view"}, {"__ftl_ustring_view", "basic_string_view"}, {"__ftl_vec_members", "vector"},
                     {"__ftl_str_members", "basic_string"}, {"__ftl_astring", "basic_string"}}, n);
}

// It is an object of a class with its name in it, or '__ranges_' and the name.
StringView cxx_range_algorithm(StringView cls, StringView member) {
    if (member.starts_with("__ranges_")) return member.substr(9);
    if (cxx_operator(member) != CxxOp::Call || !cls.contains("ranges")) return {};
    return cls.contains("__") ? cls.substr(cls.rfind("__") + 2) : member;
}

bool cxx_vouched_namespace(StringView n) { return n == "safe" || (n.starts_with("safe::") && !n.starts_with("safe::detail")); }

StringView cxx_public_function(StringView n) {
    return cxx_pair({{"__ftl_sort_any", "sort"}, {"__ftl_reverse_any", "reverse"}}, n);
}

// Members and functions of the built-in library that the tables above leave out, since Safe C++ knows them in another
// way, and for which what the flow walk assumes of any call is right: the result may borrow from every
// argument, and a call on a non-const object changes it. What is in no table is refused.
static constexpr StringView cxx_builtin_table = R"(
basic_ios operator_bool,operator!,exceptions
basic_ostream operator<<,put,flush,operator_bool,operator!,good,fail,bad,eof,clear,width,precision,fill,setf,unsetf,flags
basic_istream operator>>,operator_bool,operator!,good,fail,bad,eof,clear,ignore,unget,putback,gcount,seekg,tellg,ws
basic_ostringstream operator<<,operator_bool,operator!,good,fail,bad,eof,clear,width,precision,fill,setf,unsetf,put,flush
basic_istringstream operator>>,operator_bool,operator!,good,fail,bad,eof,clear,ignore,get,peek,unget
basic_stringstream operator<<,operator>>,operator_bool,operator!,good,fail,bad,eof,clear,ignore,get,peek,width,precision,fill,setf,put
basic_ifstream operator>>,operator_bool,operator!,good,fail,bad,eof,clear,ignore,get,peek,open
basic_ofstream operator<<,operator_bool,operator!,good,fail,bad,eof,clear,width,precision,fill,setf,put,flush,open
basic_fstream operator<<,operator>>,operator_bool,operator!,good,fail,bad,eof,clear,ignore,get,peek,open
basic_string operator+=,operator==,operator!=,operator<
vector operator==
array operator==
span operator=
basic_string_view operator=
variant operator=
tuple operator=
pair operator=
optional operator_bool,operator!
expected operator_bool,operator!
unique_ptr operator_bool,operator!,operator[]
shared_ptr operator_bool,operator!
weak_ptr operator=
function operator_bool,operator=,operator()
any operator=
unique_lock operator=
exception_ptr operator=,operator_bool
lock_guard operator=
error_code operator_bool
bitset operator[],operator&=,operator|=,operator^=,operator~,operator==
complex operator+=,operator-=,operator*=,operator/=,operator=
path operator=,operator/=,c_str,compare
error_condition operator_bool
year_month_day operator_struct_time_point
atomic load,store,exchange,fetch_add,fetch_sub,fetch_and,fetch_or,fetch_xor,compare_exchange_strong,compare_exchange_weak,operator=,operator++,operator--,operator+=,operator-=,operator&=,operator|=,operator^=,is_lock_free
duration operator+=,operator-=,operator++,operator--,operator*=,operator/=,operator-,operator+
time_point operator+=,operator-=,operator++,operator--
high_resolution_clock now
mersenne_twister_engine operator(),seed,discard
linear_congruential_engine operator(),seed,discard
random_device operator()
uniform_int_distribution operator()
uniform_real_distribution operator()
normal_distribution operator()
bernoulli_distribution operator()
back_insert_iterator operator=,operator*,operator++
front_insert_iterator operator=,operator*,operator++
insert_iterator operator=,operator*,operator++
less operator()
greater operator()
less_equal operator()
greater_equal operator()
equal_to operator()
not_equal_to operator()
plus operator()
minus operator()
multiplies operator()
hash operator()
chrono duration_cast,time_point_cast,floor,ceil,round
- tie,ref,cref,next,prev,distance,advance,make_move_iterator,to_address,addressof,forward_as_tuple,tuple_cat,apply,as_writable_bytes,static_pointer_cast,const_pointer_cast,make_error_code,to_underlying,scientific,oct,left,right,defaultfloat,noboolalpha,skipws,noskipws,ws,quoted
)";

bool cxx_builtin_known(StringView cls, StringView member) {
    static thread_local const UnorderedSet<String> known = [] {
        UnorderedSet<String> out;
        for (StringView rest = cxx_builtin_table; !rest.empty();) {
            StringView line = cxx_word(rest, "\n"), name = cxx_word(line, " "), members = cxx_word(line, " ");
            for (StringView m = cxx_word(members, ","); !m.empty(); m = cxx_word(members, ",")) out.insert(String(name) + " " + String(m));
        }
        return out;
    }();
    if (cls.starts_with("std")) cls.remove_prefix(min(cls.size(), usize(5)));
    for (StringView ns : {"chrono::", "filesystem::"})
        if (cls.starts_with(ns)) cls.remove_prefix(ns.size());
    if (const CxxLibClass* c = cxx_lib_class(cls)) // chrono::duration is in the table as duration
        if (auto m = c->members.find(interner().intern(member)); m != c->members.end()) return m->second != CxxEffect::Banned;
    const usize type = member.find('<', member.starts_with("operator") ? 11 : 0);
    if (member.starts_with("operator<<<")) member = "operator<<";
    else if (type != StringView::npos) member = member.substr(0, type);
    static constexpr StringView reads_only[] = {"operator==", "operator!=", "operator<", "operator>", "operator<=", "operator>=", "operator<=>", "what"};
    if (std::ranges::contains(reads_only, member)) return true;
    // Comparisons and arithmetic of two values. 'range | view' is no arithmetic, and nothing says what a view keeps.
    if ((cls.empty() || cls == "chrono" || cls == "filesystem") && member.starts_with("operator") && member != "operator|") return true;
    if (cls.empty() && member.starts_with("__ranges_") && cxx_lib_function_listed(member = member.substr(9))) return true;
    if (cls.contains("iter") && !cls.contains("insert") && member.starts_with("operator")) return true;
    if (cls.contains("iter") && member == "base") return true;
    // A conversion to the type inside.
    if ((cls == "atomic" || cls == "reference_wrapper" || cls == "integral_constant" || cls == "bitset") && member.starts_with("operator ")) return true;
    String key = (cls.empty() ? String("-") : String(cls)) + " " + String(member);
    for (char& c : key)
        if (&c != &key[cls.empty() ? 1 : cls.size()] && c == ' ') c = '_';
    return known.contains(key);
}

// What each runtime function does with its arguments, by letters.
// n: an object given a new value, o: one changed, f: one destroyed, p: elements written or destroyed,
// r: only read, t: text only read, by address and then length, z: text only read up to its terminator, R: an object only read whose elements the result points to, '.': a number. Then '>': the result points
// into the arguments; F: a field of the function object that is called; 0: a count of zero empties the object; *: all the others are read.
static constexpr StringView cxx_runtime_table = R"(
str_set nt
str_copy nr
str_set_char n
str_set_cstr nt
str_cat nt.t
str_from_digits nr
str_from_i64 n
str_from_u64 n
str_from_f64 n
str_from_ld n
str_fill n
str_substr nr
str_append_raw ot
str_append or
str_append_cstr ot
str_push o
str_setlen o0
str_resize_zeroed o0
str_resize o0
str_reserve o
str_shrink o
str_splice o..t
str_cstr R>
str_capacity r
str_eq rr
str_eq_raw rt
str_lt rr
str_cmp rr
str_cmp_raw rt
str_cmp_lit rt
str_cmp_cstr rt
str_range ..r
str_len_check ..r
str_free f
sv_eq t.t
vec_free f
arr::__dtor_array f.
vec_resize n
vec_resize_uninit n
vec_copy nr
vec_copy_assign nr
vec_assign_il nr
vec_push_slot o>
vec_grow o>
vecx_slot o.p>
vecx_finish rr
vec_regrow o
vec_reserve o
vec_set_capacity o
vec_fill_copy or
vec_assign_fill o.r
vec_erase o
vec_insert_gap o>
vec_reloc_copy pp.p
copy pr
copyc pr
destroy p
destroy_fwd p
range_assign nrr
check_index .
hard_index .
alloc_exc .
exc_end .
fmt_capture_begin n
fmt_end .
callable_manage ...
function_call F.*>
bad_variant .
fmt_str t.....
fmt_int .
fmt_f64 .
fmt_f32 .
fmt_f64_plain .
put_char .
put_str t.
put_fmt_str z...
put_fmt_cstr z
fprint_s rz.
fprint_open .
fprint_close .r
put_fmt_char .
put_fmt_int .
put_fmt_i32 .
put_fmt_f64 .
put_i32 .
guard_acquire .
guard_release ..
alloc .
print_to .r.
fnptr_call .*>
)";

const CxxOnlyWith* cxx_only_with(StringView name) {
    static constexpr CxxOnlyWith table[] = {
        {"signal", "13 -2", {62, "a handler can stop any code at any point: the one use is the statement signal(SIGPIPE, SIG_IGN)"}, true},
        {"fcntl", "_ 3; _ 4 #", {61, "other commands take a pointer or make a new descriptor: only fcntl(fd, F_GETFL) and fcntl(fd, F_SETFL, flags)"}},
        {"setprecision", "0..1000", {28, "a huge precision overruns the library's buffer: use a constant of at most 1000, or std::format with a precision"}},
        {"sync_with_stdio", "1", {45, "std::cin can be read from several threads only while this is on: leave it"}},
        {"fflush", "stdout|stderr", {64, "any other FILE may be closed already: flush stdout or stderr"}},
    };
    for (const CxxOnlyWith& x : table)
        if (name == x.name) return &x;
    return nullptr;
}
bool CxxOnlyWith::allows(const Vec<CxxArgument>& given) const {
    for (StringView rest = arguments; !rest.empty();) {
        StringView list = cxx_word(rest, ";");
        const bool ok = std::ranges::all_of(given, [&](const CxxArgument& a) {
            StringView word = cxx_word(list, " ");
            if (word == "_" || (word == "#" && a.number)) return true;
            if (const usize to = word.find(".."); a.constant && !word.empty() && word[0] <= '9')
                return a.value >= std::atoll(String(word).c_str()) && a.value <= std::atoll(String(to == word.npos ? word : word.substr(to + 2)).c_str());
            while (!word.empty())
                if (cxx_word(word, "|") == a.name) return true;
            return false;
        });
        if (ok && cxx_word(list, " ").empty()) return true;
    }
    return false;
}
StringView cxx_runtime_effects(StringView n) {
    static thread_local const StringMap<StringView> table = [] {
        StringMap<StringView> out;
        for (StringView rest = cxx_runtime_table; !rest.empty();) {
            StringView line = cxx_word(rest, "\n"), name = cxx_word(line, " "), rule = cxx_word(line, " ");
            if (!name.empty()) out["__ftl_" + String(name)] = rule;
        }
        return out;
    }();
    auto it = table.find(String(n));
    return it == table.end() ? StringView() : it->second;
}

//@end

String cxx_plain_name(String s) {
    for (StringView from : {StringView("__ftl_own_std"), StringView("__1::")})
        for (usize at; (at = s.find(from)) != String::npos;) s.replace(at, from.size(), from[2] == 'f' ? "std" : "");
    return s;
}

}
