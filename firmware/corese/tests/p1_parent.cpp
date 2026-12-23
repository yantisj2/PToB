// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#include "g1_parent_selection.hpp"
#include <cassert>
#include <initializer_list>

int main(){
  for(uint64_t age:{300000,375000,500000,750000,1500000}){
    v12::G1ParentSelection parent;
    parent.seen(22,true,-50,1000000);
    parent.bind(22,122,1,1000000,true);
    parent.authenticated(22,true,122,900,901,1,1000000);
    parent.diagnostic(true);
    parent.locked(false,62000000);
    assert(parent.needs_alternative());
    const auto until=62000000+age;
    parent.correction(22,until);
    parent.seen(33,true,-25,until-50000);
    assert(parent.protected_parent(until-1)&&!parent.choose(until-1));
    parent.correction(33,until+1);
    assert(!parent.protected_parent(until)&&parent.choose(until)==33);
    parent.correction(22,until+age);
    parent.bind(22,123,1,until+1,true);
    assert(!parent.protected_parent(until+2));
  }
}
