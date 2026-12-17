#include "../Source/SpectrumMath.h"
#include <cassert>
#include <cmath>
#include <iostream>
int main(){using spectrum_math::pinkVideoCorrectionDb; assert(pinkVideoCorrectionDb(10)==2);assert(pinkVideoCorrectionDb(50)==2);assert(pinkVideoCorrectionDb(250)==4);assert(pinkVideoCorrectionDb(1000)==6);assert(pinkVideoCorrectionDb(6000)==7);assert(pinkVideoCorrectionDb(20000)==7);assert(std::abs(pinkVideoCorrectionDb(std::sqrt(250.*1000.))-5)<1e-10);double prev=0;for(int f=1;f<22000;++f){auto v=pinkVideoCorrectionDb(f);assert(std::isfinite(v)&&v>=prev&&v<=7);prev=v;}std::cout<<"OK: perfil visual, anclas, interpolacion logaritmica y limites\n";}
