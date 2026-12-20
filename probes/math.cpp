struct Pair { int a,b; };
template<typename T> T add(T a,T b) { return a+b; }
extern "C" Pair pair(int a,int b,int c,int d,int e) {
    return {add(a,b)*c,d-e};
}
extern "C" double select_double(int which,double a,double b) {
    return which ? a : b;
}
