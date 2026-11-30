IOReturn Navi48UserClient::doOwnedClockDiagnostic(IOExternalMethodArguments*args){
    if(args->scalarInputCount!=2||!args->scalarInput||args->structureInputSize||args->scalarOutputCount||
       !args->structureOutput||args->structureOutputSize!=sizeof(Navi48OwnedClockReport)||args->scalarInput[0]>1u)
        return kIOReturnBadArgument;
    // Fixed-size IOUserClient kernel output buffer; avoid a 4KiB stack copy.
    auto*out=static_cast<Navi48OwnedClockReport*>(args->structureOutput);
    const int rc=n48dcn::ownedClockDiagnostic(*owner,(uint32_t)args->scalarInput[0],args->scalarInput[1],out);
    if(rc)return rc==2?kIOReturnBusy:kIOReturnBadArgument;
    args->structureOutputSize=sizeof(*out);return kIOReturnSuccess;
}
